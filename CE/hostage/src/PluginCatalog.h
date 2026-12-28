#pragma once

#include "HostTypes.h"

#include <map>
#include <mutex>

// PluginCatalog — Hostage's persistent, class-level VST3 catalogue.
//
// Reuse rulings and the reasoning behind this file's shape are in
// docs/design/instrument-host-integration-audit.md. The two that matter here:
//
//   CLASS-LEVEL, NOT MODULE-LEVEL. One .vst3 module can expose several selectable classes, so
//   the catalogue stores one record per exposed class under its module, and identity is the
//   class's `ceId` — the old framework's plug-in description identifier string, computed by the
//   scanner worker from the loaded module. Display names are metadata, never identity. The same
//   class installed in two locations produces two module records with equal ceIds; grouping
//   those is a browser concern, not a storage one.
//
//   NO PLUG-IN CODE. This type is compiled into the host and into plain test executables that
//   run on any machine. Nothing here loads a plug-in — the per-class `descriptionXml` is carried
//   as the opaque string the worker produced, and only code that actually instantiates a
//   plug-in (the live worker) parses it back into a description. (ported: this said it used
//   the old framework's core module only; it is the standard library and our own base now.)
//
// Failure state lives with the module because that is what the scanner can attribute: a crash
// or hang kills the helper process while exactly one module is on its plate. A quarantined
// module is skipped by every future scan until the user clears it — never silently retried,
// and never deleted (`missing` is a flag for the same reason: history survives an unplugged
// drive or an uninstalled plug-in).
//
// ARCHITECTURE IS READ, NOT ATTEMPTED (§17.1 "Architecture check", §17.2 "Validate capability
// and architecture records"). A 32-bit plug-in in a 64-bit host cannot load, and finding that
// out by handing it to the scanner costs a process launch and produces a failure indis-
// tinguishable from a broken plug-in — so the module gets quarantined for being the wrong
// shape, which is wrong twice over. The architecture is instead read from the file: a VST3
// bundle names its slices in directories, and a bare module names itself in its own binary
// header. Neither needs the module loaded, so this stays plain and runs everywhere.
//
// A wrong-architecture module is `unsupported`, which is deliberately NOT `quarantined`: it is
// not broken and there is nothing to retry. It stays in the catalogue with its reason, it is
// kept out of the browser (offering something that cannot load is a lie), and the reason is
// there when somebody asks why their plug-in is not in the list. When the architecture cannot
// be determined the module is treated as supported — silence is not evidence, and hiding a
// working plug-in because a header was unfamiliar is the worse failure.
//
// ported: two stamps changed in kind. A module's fingerprint and a snapshot's token were the old
// framework's 64-bit string hash; they are FNV-1a 64 now (WorkerHash.h), so every module in a
// catalogue written before is rescanned once, and a snapshot's URL changes once. The catalogue's
// file is the same JSON as before.

namespace conspire::host
{

/** Where the WebView is allowed to read plug-in artwork from.

    A snapshot lives wherever the vendor installed the plug-in, which is an arbitrary absolute
    path, and the frontend is a browser: handing it a path to fetch would mean a resource
    provider that serves any file it is asked for. So it does not get a path. The service
    registers the files it has decided are serveable and hands out an opaque token; the
    provider serves a token or nothing. The set of readable files is exactly the set the
    catalogue put here, which is the property that makes this safe rather than the string
    checks a path-based version would need. */
class PluginSnapshotRegistry
{
public:
    static PluginSnapshotRegistry& instance();

    /** Registers a file and returns its token, or an empty string if the file is not there.
        Registering the same class twice is a no-op that returns the same token. */
    std::string publish (const std::string& ceId, const fs::path& snapshot);

    /** The file for a token, or an empty path for anything unregistered. */
    fs::path resolve (const std::string& token) const;

    /** The URL the frontend loads a token from: absolute, at the WebView resource provider's
        root, so it reaches the provider whichever origin served the page (a dev build's page
        comes from Vite, and a relative route went there instead). ported: the root was the old
        framework's web browser's; it is the one our WebView (CONspire's, over choc) serves its
        resources from now, with no custom scheme set. */
    static std::string routeUrl (const std::string& token)
    {
       #if defined (_WIN32)
        return "https://choc.localhost/plugin-snapshot/" + token;
       #else
        return "choc://choc.choc/plugin-snapshot/" + token;
       #endif
    }

private:
    mutable std::mutex lock;
    std::map<std::string, std::string> pathsByToken;
};

struct PluginClassRecord
{
    std::string ceId;             // stable CONspire identity: the plug-in description's identifier string
    std::string name;
    std::string vendor;
    std::string version;
    std::string category;
    bool isInstrument = false;
    /** Which plug-in format this class came from (Stage 7, §18.9.6). "VST3" today; the field
        exists so a second format is a REGISTRATION rather than a rewrite — the catalogue, the
        library, the parameter model, the editor host and the state path all key off the same
        record, and none of them care which format produced it. An absent value reads as VST3,
        which is what every pre-Stage-7 catalogue on disk contains. */
    std::string formatName { "VST3" };
    std::string descriptionXml;   // lossless plug-in description XML (the worker's), opaque at this layer
    /** The vendor's own picture of this plug-in, if it shipped one: VST3 defines
        Contents/Resources/Snapshots as PNGs named by class UID, and the scan worker reads that
        folder while it is there. An absolute path at scan time, empty when the vendor shipped
        nothing — which is most of them, and why the UI still needs a generated fallback. */
    std::string snapshotPath;
};

struct ModuleRecord
{
    std::string path;             // the .vst3 file or bundle directory
    std::string fingerprint;      // PluginCatalog::fingerprintFor at last scan
    std::string lastScanned;      // ISO 8601, empty until first successful scan
    bool missing = false;
    bool quarantined = false;
    int failureCount = 0;
    std::string lastFailureReason;
    /** What the module's own file says it is: "x86", "x86_64", "arm64", or several of those
        for a fat bundle. Empty means the check could not tell, which reads as supported. */
    StringList architectures;
    std::vector<PluginClassRecord> classes;

    /** False only when the architectures are known AND this host's is not among them. */
    bool architectureSupported() const;

    /** Why the browser is not offering this module, or empty when it is. */
    std::string unavailableReason() const;
};

struct ModuleScanResult
{
    std::string modulePath;
    std::string fingerprint;
    std::vector<PluginClassRecord> classes;
};

class PluginCatalog
{
public:
    enum class SaveFailure { none, unreadableSource, newerSchema, lockUnavailable, writeFailed };

    /** Replaces the in-memory catalogue with the file's contents. A missing file is an empty
        catalogue and returns true; unparseable content returns false and leaves the catalogue
        empty rather than half-loaded. */
    bool loadFrom (const fs::path& file);

    /** Merges this instance's module-level changes into the latest on-disk catalogue while a
        same-process and cross-process lock are held. An unreadable/newer catalogue is never
        replaced by an empty or downgraded one. */
    [[nodiscard]] bool saveTo (const fs::path& file);
    SaveFailure lastSaveFailure() const noexcept { return saveFailure; }

    /** Upserts the module and its classes. A successful scan clears failure state, quarantine
        and the missing flag — the module just proved itself. Zero classes is still a success
        (a module this platform cannot load, or one exposing nothing). `whenMs` is milliseconds
        since 1970 (ported: was the old framework's time). */
    void commitScanResult (const ModuleScanResult& result,
                           std::int64_t whenMs = cb::nowMs());

    /** Records a failed scan. Increments the failure count, keeps any previously scanned
        classes (stale beats gone), and quarantines when asked — the coordinator decides the
        policy, this stores the outcome. */
    void recordFailure (const std::string& modulePath,
                        const std::string& fingerprint,
                        const std::string& reason,
                        bool quarantineNow);

    /** Manual retry: clears quarantine and the failure count so the next scan tries again. */
    void clearQuarantine (const std::string& modulePath);

    /** True when a scan job is warranted: an unknown module, a changed fingerprint, or a module
        that was missing and is back. Quarantined modules always return false — release them
        with clearQuarantine, not by rescanning. */
    bool needsRescan (const std::string& modulePath, const std::string& currentFingerprint) const;

    /** Marks every catalogued module absent from `presentPaths` as missing, and every one
        present as not missing. Never deletes a record. */
    void markMissingExcept (const StringList& presentPaths);

    const ModuleRecord* findModule (const std::string& modulePath) const;

    /** Every instrument class from modules that are present and not quarantined — the default
        browser projection. */
    std::vector<PluginClassRecord> instrumentClasses() const;
    /** The non-instrument classes of healthy modules — the effect picker's projection
        (Stage 5), same health rules as the instrument browser's. */
    std::vector<PluginClassRecord> effectClasses() const;

    const std::vector<ModuleRecord>& allModules() const   { return modules; }
    int numModules() const                                { return static_cast<int> (modules.size()); }

    /** Records the architectures read from a module's own files, without scanning it. Creates
        the record if this is the first time the module has been seen, so a wrong-architecture
        module is catalogued with its reason rather than silently skipped. */
    void recordArchitectures (const std::string& modulePath, const StringList& architectures);

    /** The architecture slices a module declares, read from the file rather than by loading it:
        a VST3 bundle's `Contents/<arch>-<os>` directory names, or the machine field in a bare
        module's own binary header (PE, ELF and Mach-O are all recognised). Empty when nothing
        recognisable was found — that is "could not tell", never "unsupported". */
    static StringList architecturesOf (const fs::path& moduleFileOrBundle);

    /** The architecture this build runs as, in the same vocabulary architecturesOf returns. */
    static std::string hostArchitecture();

    /** Change-detection stamp for a module file or bundle directory. For a directory the walk
        is recursive and sorted by relative path, so the stamp is deterministic and moves when
        any inner binary does — a bundle's own mtime does not reliably change when its contents
        do. Size + mtime, not content hashes: cheap enough to run on every scan pass. */
    static std::string fingerprintFor (const fs::path& moduleFileOrBundle);

private:
    ModuleRecord* find (const std::string& modulePath);

    std::vector<ModuleRecord> modules;
    std::vector<ModuleRecord> baselineModules;
    std::string baselinePath, baselineText;
    bool hasFileBaseline = false;
    bool baselineFileExisted = false;
    bool saveBlocked = false;
    SaveFailure saveFailure = SaveFailure::none;
};

} // namespace conspire::host
