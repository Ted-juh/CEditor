#include "PluginScannerCoordinator.h"
#include "PluginSnapshotPath.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <set>
#include <thread>

namespace conspire::host
{

namespace
{
    PluginClassRecord classFromPluginElement (const juce::XmlElement& e,
                                              const juce::File& module)
    {
        PluginClassRecord c;
        c.ceId         = e.getStringAttribute ("ceId");
        c.formatName   = e.getStringAttribute ("format", "VST3");
        c.name         = e.getStringAttribute ("name");
        c.vendor       = e.getStringAttribute ("manufacturer");
        c.version      = e.getStringAttribute ("version");
        c.category     = e.getStringAttribute ("category");
        c.isInstrument = e.getBoolAttribute ("isInstrument");
        c.snapshotPath = validatedVst3Snapshot (module, e.getStringAttribute ("ceSnapshot"))
                             .getFullPathName();
        c.descriptionXml = e.toString (juce::XmlElement::TextFormat().singleLine());
        return c;
    }
}

PluginScannerCoordinator::PluginScannerCoordinator (Options optionsToUse)
    : options (std::move (optionsToUse))
{
}

PluginScannerCoordinator::JobResult PluginScannerCoordinator::runOneJob (const juce::String& modulePath)
{
    JobResult job;

    // Checked here because ChildProcess::start cannot be trusted to report it: on POSIX the
    // fork succeeds and the exec fails in the child, so a missing worker would otherwise
    // masquerade as a module crash — and quarantine an innocent module.
    if (! options.workerExecutable.existsAsFile())
    {
        job.status = JobStatus::launchFailed;
        job.detail = "scanner worker not found: " + options.workerExecutable.getFullPathName();
        return job;
    }

    juce::StringArray args;
    args.add (options.workerExecutable.getFullPathName());
    args.add ("--scan");
    args.add (modulePath);

    juce::ChildProcess child;
    if (! child.start (args, juce::ChildProcess::wantStdOut))
    {
        job.status = JobStatus::launchFailed;
        job.detail = "could not start " + options.workerExecutable.getFullPathName();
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
        const auto deadline = juce::Time::currentTimeMillis() + options.perModuleTimeoutMs;
        while (! readingFinished.load (std::memory_order_acquire))
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (25));
            if (readingFinished.load (std::memory_order_acquire))
                return;
            if (juce::Time::currentTimeMillis() >= deadline)
            {
                timedOut.store (true, std::memory_order_release);
                child.kill();
                return;
            }
        }
    });

    juce::String output;
    char buffer[8192];
    for (;;)
    {
        const auto bytesRead = child.readProcessOutput (buffer, (int) sizeof (buffer));
        if (bytesRead <= 0)
            break;
        output += juce::String::fromUTF8 (buffer, bytesRead);
    }

    readingFinished.store (true, std::memory_order_release);
    watchdog.join();
    child.waitForProcessToFinish (2000);

    if (timedOut.load (std::memory_order_acquire))
    {
        job.status = JobStatus::timedOut;
        job.detail = "no result within " + juce::String (options.perModuleTimeoutMs) + " ms";
        return job;
    }

    const auto exitCode = (int) child.getExitCode();

    const auto parsed = juce::XmlDocument::parse (output);
    const bool isScanResult = parsed != nullptr && parsed->hasTagName ("SCANRESULT");

    if (! isScanResult)
    {
        job.status = exitCode == 0 ? JobStatus::badOutput : JobStatus::crashed;
        job.detail = exitCode == 0 ? "unparseable scanner output"
                                   : "scanner exited with code " + juce::String (exitCode);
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
        job.detail = "scanner exited with code " + juce::String (exitCode);
        return job;
    }

    job.status = JobStatus::ok;
    job.result.modulePath = modulePath;
    for (const auto* plugin : parsed->getChildWithTagNameIterator ("PLUGIN"))
        job.result.classes.add (classFromPluginElement (*plugin, juce::File (modulePath)));

    return job;
}

PluginScannerCoordinator::ScanOutcome PluginScannerCoordinator::scanModules (const juce::StringArray& modulePaths,
                                                                             PluginCatalog& catalog, ScanScope scope)
{
    const auto log = [this] (const juce::String& line)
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
        const auto architectures = PluginCatalog::architecturesOf (juce::File (path));
        catalog.recordArchitectures (path, architectures);

        if (const auto* checked = catalog.findModule (path);
            checked != nullptr && ! checked->architectureSupported())
        {
            ++outcome.skippedUnsupported;
            log ("skipped, " + checked->unavailableReason() + ": " + path);
            continue;
        }

        const auto fingerprint = PluginCatalog::fingerprintFor (juce::File (path));
        if (! catalog.needsRescan (path, fingerprint))
        {
            ++outcome.skippedUnchanged;
            continue;
        }

        log ("scanning: " + path);
        options.markerDirectory.createDirectory();
        marker.replaceWithText (path);

        auto job = runOneJob (path);

        if (job.status == JobStatus::ok)
        {
            job.result.fingerprint = fingerprint;
            catalog.commitScanResult (job.result);
            ++outcome.scanned;
        }
        else
        {
            // A crash or hang just cost a process; do not walk into it again unprompted.
            // Reported errors and garbage output get options.failuresBeforeQuarantine tries.
            const bool violent = job.status == JobStatus::timedOut
                              || job.status == JobStatus::crashed;
            const int priorFailures = existing != nullptr ? existing->failureCount : 0;
            const bool quarantineNow = violent
                                    || priorFailures + 1 >= options.failuresBeforeQuarantine;

            catalog.recordFailure (path, fingerprint, job.detail, quarantineNow);
            ++outcome.failed;
            log ("scan failed (" + job.detail + (quarantineNow ? "), quarantined: " : "): ") + path);
        }

        marker.deleteFile();
    }

    return outcome;
}

juce::File PluginScannerCoordinator::markerFile (const juce::File& markerDirectory)
{
    return markerDirectory.getChildFile ("scan-active.marker");
}

juce::String PluginScannerCoordinator::pendingMarkerModule (const juce::File& markerDirectory)
{
    const auto marker = markerFile (markerDirectory);
    return marker.existsAsFile() ? marker.loadFileAsString().trim() : juce::String();
}

juce::StringArray PluginScannerCoordinator::enumerateVst3Candidates (const juce::Array<juce::File>& roots)
{
    juce::StringArray found;

    // Recursive by hand rather than a wildcard iterator: a .vst3 can be a bundle DIRECTORY,
    // and the walk must record it and not descend into it.
    std::set<std::filesystem::path> ancestors;
    std::function<void (const juce::File&)> walk = [&] (const juce::File& dir)
    {
        std::error_code error;
        const auto absolute = std::filesystem::canonical(std::filesystem::u8path(dir.getFullPathName().toRawUTF8()), error);
        if (error || !ancestors.insert(absolute).second)
            return;
        for (const auto& entry : juce::RangedDirectoryIterator (dir, false, "*",
                                                                juce::File::findFilesAndDirectories))
        {
            const auto f = entry.getFile();

            if (f.hasFileExtension ("vst3")
               #if JUCE_LINUX
                || (f.isDirectory() && f.hasFileExtension ("lv2"))
                || (f.existsAsFile() && f.hasFileExtension ("clap"))
               #endif
               )
                found.add (f.getFullPathName());
            else if (f.isDirectory())
                walk (f);
        }
        ancestors.erase(absolute);
    };

    for (const auto& root : roots)
        if (root.isDirectory())
            walk (root);

    found.sort (false);
    found.removeDuplicates (false);
    return found;
}

juce::Array<juce::File> PluginScannerCoordinator::defaultVst3Roots()
{
    juce::Array<juce::File> roots;

    const auto addIfPresent = [&roots] (const juce::File& f)
    {
        if (f.isDirectory())
            roots.add (f);
    };

   #if JUCE_WINDOWS
    addIfPresent (juce::File ("C:\\Program Files\\Common Files\\VST3"));
    addIfPresent (juce::File ("C:\\Program Files (x86)\\Common Files\\VST3"));

    const auto localAppData = juce::SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    if (localAppData.isNotEmpty())
        addIfPresent (juce::File (localAppData).getChildFile ("Programs")
                                               .getChildFile ("Common")
                                               .getChildFile ("VST3"));
   #elif JUCE_LINUX
    addIfPresent(juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".vst3"));
    addIfPresent(juce::File("/usr/local/lib/vst3"));
    addIfPresent(juce::File("/usr/lib/vst3"));
    addIfPresent (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".lv2"));
    addIfPresent (juce::File ("/usr/lib/lv2"));
    addIfPresent (juce::File ("/usr/local/lib/lv2"));
    addIfPresent (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".clap"));
    addIfPresent (juce::File ("/usr/lib/clap"));
    addIfPresent (juce::File ("/usr/local/lib/clap"));
    for (const auto* variable : { "LV2_PATH", "CLAP_PATH" })
        for (const auto& path : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable (variable, {}), ":", {}))
            if (juce::File::isAbsolutePath (path))
                addIfPresent (juce::File (path));
   #elif JUCE_MAC
    addIfPresent(juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                     .getChildFile("Library/Audio/Plug-Ins/VST3"));
    addIfPresent(juce::File("/Library/Audio/Plug-Ins/VST3"));
   #endif
    return roots;
}

} // namespace conspire::host
