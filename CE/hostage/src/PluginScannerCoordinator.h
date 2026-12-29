#pragma once

#include "PluginCatalog.h"
#include <functional>

// PluginScannerCoordinator — runs Hostage's out-of-process VST3 scan (and CLAP, LV2, and on
// macOS the Audio Units, which are one "module" of their own: audioUnitModule).
//
// VST3 modules are third-party executable code, so the editor process never loads one to ask
// what it contains. The coordinator hands each module to a helper executable
// (HoSTagePluginScanner, one clearly identified module per job), waits with a timeout, and
// classifies what came back. A crash or hang costs one short-lived child process and gets
// attributed to exactly one module; the scan then continues with the next.
//
// The worker protocol is one XML document on stdout:
//
//   <SCANRESULT module="C:\...\Thing.vst3">
//     <PLUGIN name="..." manufacturer="..." version="..." category="..."
//             isInstrument="1" ceId="VST3-..." ... />   (the plug-in description XML + ceId)
//   </SCANRESULT>
//
// or <SCANRESULT ...><ERROR message="..."/></SCANRESULT> with a nonzero exit for a failure the
// worker could still report. Exit code 0 with a parseable document is the only success. The
// document stays far below pipe capacity, which is what lets runOneJob use the simple
// wait-then-read shape below instead of incremental pipe draining.
//
// ported: the document is still XML, because the scanner worker that writes it is not ported
// yet (step 14); it is read by our own small reader (MiniXml.h).
//
// THE DEAD-MAN MARKER is for the coordinator's own process dying, not the worker's: before a
// job launches, the module's path is written to scan-active.marker in the marker directory,
// and it is removed once the outcome is recorded. After an abnormal editor termination,
// pendingMarkerModule() names the module that was on the plate so startup can quarantine it
// instead of walking into the same wall.
//
// Quarantine policy lives here, storage lives in the catalogue: a crash or timeout quarantines
// immediately (the module just took a process down — retrying it unprompted is hostile), while
// reported errors and garbage output quarantine only after repeating, since they can be a
// licence dialog's collateral or a transient. Plain code only — tests drive this against a stub
// worker on any machine.

namespace conspire::host
{

class PluginScannerCoordinator
{
public:
    struct Options
    {
        fs::path workerExecutable;
        fs::path markerDirectory;
        int perModuleTimeoutMs = 30'000;
        int failuresBeforeQuarantine = 2;                 // for non-crash failures
        std::function<void (const std::string&)> log;     // optional progress sink
        std::function<bool()> shouldContinue;             // optional; checked between modules so
                                                          // a shutdown does not wait out a scan
    };

    explicit PluginScannerCoordinator (Options optionsToUse);

    enum class JobStatus
    {
        ok,             // exit 0, parseable SCANRESULT
        timedOut,       // killed after perModuleTimeoutMs
        crashed,        // process died: nonzero exit and no parseable document
        reportedError,  // worker delivered an ERROR document
        badOutput,      // exit 0 but stdout was not a SCANRESULT
        launchFailed    // the worker process could not be started
    };

    struct JobResult
    {
        JobStatus status = JobStatus::launchFailed;
        ModuleScanResult result;   // filled for ok
        std::string detail;        // failure reason / error message
    };

    /** One module through the worker, blocking. Exposed for tests; scanModules is the loop. */
    JobResult runOneJob (const std::string& modulePath);

    struct ScanOutcome
    {
        int scanned = 0;
        int skippedUnchanged = 0;
        int skippedQuarantined = 0;
        int skippedUnsupported = 0;   // wrong architecture for this host (§17.1)
        int failed = 0;
    };

    /** Marks missing modules, skips unchanged and quarantined ones, scans the rest, and
        records every outcome in the catalogue. Blocking — the caller owns threading (the
        bridge job runs this off the message thread; tests call it directly). Saving the
        catalogue is the caller's decision, after this returns. */
    enum class ScanScope { allFolders, selectedModules };
    ScanOutcome scanModules (const StringList& modulePaths, PluginCatalog& catalog,
                             ScanScope scope = ScanScope::allFolders);

    static fs::path markerFile (const fs::path& markerDirectory);

    /** The module named by a leftover dead-man marker, or empty when there is none. */
    static std::string pendingMarkerModule (const fs::path& markerDirectory);

    /** Every .vst3 entry (file or bundle directory) under the given roots, recursively —
        without descending into a bundle. Each by its real path (links resolved), so the same
        bundle reached through two folders is one candidate. Sorted, deduplicated. */
    static StringList enumerateVst3Candidates (const std::vector<fs::path>& roots);

    /** The standard platform VST3 locations that exist on this machine,
        before any user-added paths. */
    static std::vector<fs::path> defaultVst3Roots();

    /** The modules that are not found in folders but asked of the system: on macOS the one that
        stands for every Audio Unit (audioUnitModule, AudioUnitModule.h); elsewhere none. A full
        scan scans them beside the folders' candidates. */
    static StringList systemModules();

    /** A module's fingerprint (PluginCatalog::fingerprintFor). The Audio Units' module has no
        file: its fingerprint is the folders components are installed in (and the applications,
        which carry version 3 units), listed with their times, so installing one rescans it. */
    static std::string fingerprintOf (const std::string& modulePath);

private:
    Options options;
};

} // namespace conspire::host
