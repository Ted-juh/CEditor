#include "PluginCatalog.h"
#include "MachOArchitectures.h"
#include "WorkerHash.h"

#include <cb/ProcessLock.h>
#include <cv/Json.h>

#include <algorithm>
#include <fstream>
#include <mutex>
#include <set>

namespace conspire::host
{

namespace
{
    cv::Value classToVar (const PluginClassRecord& c)
    {
        cv::Object obj;
        obj.set ("ceId",           c.ceId);
        obj.set ("name",           c.name);
        obj.set ("vendor",         c.vendor);
        obj.set ("version",        c.version);
        obj.set ("category",       c.category);
        obj.set ("isInstrument",   c.isInstrument);
        obj.set ("formatName",     c.formatName);
        obj.set ("descriptionXml", c.descriptionXml);
        obj.set ("snapshotPath", c.snapshotPath);
        return cv::Value (std::move (obj));
    }

    PluginClassRecord classFromVar (const cv::Value& v)
    {
        PluginClassRecord c;
        c.ceId           = textOf (prop (v, "ceId"));
        c.name           = textOf (prop (v, "name"));
        c.vendor         = textOf (prop (v, "vendor"));
        c.version        = textOf (prop (v, "version"));
        c.category       = textOf (prop (v, "category"));
        c.isInstrument   = boolOf (propOr (v, "isInstrument", false));
        // Absent = a catalogue written before formats were named, and everything in one is VST3.
        c.formatName     = textOf (propOr (v, "formatName", "VST3"));
        c.descriptionXml = textOf (prop (v, "descriptionXml"));
        c.snapshotPath   = textOf (prop (v, "snapshotPath"));
        return c;
    }

    /** The first `numBytes` of a file, or fewer if that is all there is. Binary headers are
        tiny and we never want the whole plug-in in memory. */
    std::vector<std::uint8_t> readHead (const fs::path& file, int numBytes)
    {
        std::vector<std::uint8_t> block;
        std::ifstream in (file, std::ios::binary);
        if (in)
        {
            block.resize (static_cast<size_t> (numBytes));
            in.read (reinterpret_cast<char*> (block.data()), numBytes);
            block.resize (static_cast<size_t> (in.gcount()));
        }
        return block;
    }

    std::uint32_t leWord (const std::vector<std::uint8_t>& b, size_t offset, size_t width)
    {
        if (offset + width > b.size())
            return 0;

        std::uint32_t value = 0;
        for (size_t i = 0; i < width; ++i)
            value |= (std::uint32_t) b[offset + i] << (8 * i);
        return value;
    }

    /** A bare module names its architecture in its own header. Three formats, because the
        product is Windows and the tests run on Linux and the platform matrix contemplates a
        macOS port — and reading three magic numbers is cheaper than pretending the other two
        do not exist. An unrecognised header returns empty: "could not tell". */
    std::string architectureFromBinaryHeader (const fs::path& file)
    {
        const auto head = readHead (file, 4096);
        if (head.size() < 8)
            return {};

        const auto* bytes = head.data();

        // PE (Windows). The DOS stub points at the PE header; IMAGE_FILE_HEADER.Machine is the
        // two bytes after the four-byte signature.
        if (bytes[0] == 'M' && bytes[1] == 'Z')
        {
            const auto peOffset = (size_t) leWord (head, 0x3C, 4);
            if (peOffset + 6 <= head.size() && leWord (head, peOffset, 4) == 0x00004550) // "PE\0\0"
            {
                switch (leWord (head, peOffset + 4, 2))
                {
                    case 0x014c: return "x86";
                    case 0x8664: return "x86_64";
                    case 0xaa64: return "arm64";
                    default:     return {};
                }
            }
            return {};
        }

        // ELF (Linux). e_machine is a halfword at 0x12; the file's own endianness is at 0x05,
        // and a cross-endian plug-in is not a case this host can run anyway.
        if (bytes[0] == 0x7f && bytes[1] == 'E' && bytes[2] == 'L' && bytes[3] == 'F')
        {
            if (bytes[5] != 1)  // not little-endian
                return {};

            switch (leWord (head, 0x12, 2))
            {
                case 0x03: return "x86";
                case 0x3e: return "x86_64";
                case 0xb7: return "arm64";
                default:   return {};
            }
        }

        // Mach-O (macOS), thin only — a fat binary is a wrapper around several of these and a
        // bundle is how VST3 carries one, so the directory walk below covers that case.
        const auto machMagic = leWord (head, 0, 4);
        if (machMagic == 0xfeedface || machMagic == 0xfeedfacf)
        {
            switch (leWord (head, 4, 4))
            {
                case 0x00000007: return "x86";
                case 0x01000007: return "x86_64";
                case 0x0100000c: return "arm64";
                default:         return {};
            }
        }

        return {};
    }

    StringList binaryArchitectures (const fs::path& file)
    {
        const auto head = readHead (file, 4096);
        StringList found;
        for (const auto arch : machOArchitectures ({ head.data(), head.size() }))
            found.emplace_back (arch);
        if (found.empty())
            if (const auto thin = architectureFromBinaryHeader (file); ! thin.empty()) found.push_back (thin);
        return found;
    }

    /** VST3 bundles name their slices: Contents/x86_64-win, Contents/x86-win,
        Contents/aarch64-linux, Contents/MacOS. Everything before the first '-' is the
        architecture, spelled the way the VST3 SDK spells it. */
    std::string architectureFromSliceDirectory (const std::string& directoryName)
    {
        const auto arch = txt::toLowerCase (txt::upToFirstOccurrenceOf (directoryName, "-", false, false));

        if (arch == "x86_64" || arch == "x86-64")      return "x86_64";
        if (arch == "x86" || arch == "i386")           return "x86";
        if (arch == "arm64" || arch == "aarch64")      return "arm64";

        return {};
    }

    /** The files (not folders) directly in a folder. */
    std::vector<fs::path> childFiles (const fs::path& folder)
    {
        std::vector<fs::path> files;
        std::error_code error;
        for (fs::directory_iterator it (folder, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
            if (it->is_regular_file (error))
                files.push_back (it->path());
        return files;
    }

    bool containsSubDirectories (const fs::path& folder)
    {
        std::error_code error;
        for (fs::directory_iterator it (folder, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
            if (it->is_directory (error))
                return true;
        return false;
    }

    /** A file's change time as a number that moves when the file does. (ported: was the old
        file type's milliseconds since 1970; the stamp it feeds is hashed, so the clock's own
        count serves.) */
    long long modificationStamp (const fs::path& file)
    {
        std::error_code error;
        const auto time = fs::last_write_time (file, error);
        return error ? 0 : static_cast<long long> (time.time_since_epoch().count());
    }
}

PluginSnapshotRegistry& PluginSnapshotRegistry::instance()
{
    static PluginSnapshotRegistry registry;
    return registry;
}

std::string PluginSnapshotRegistry::publish (const std::string& ceId, const fs::path& snapshot)
{
    std::error_code error;
    if (ceId.empty() || ! fs::is_regular_file (snapshot, error))
        return {};

    // Derived from the class identity, so the same plug-in keeps the same URL across restarts
    // and the frontend can cache it. Opaque on purpose: it names nothing about the filesystem.
    const auto token = workerHashHex (ceId);
    const std::scoped_lock guard (lock);
    pathsByToken[token] = pathText (snapshot);
    return token;
}

fs::path PluginSnapshotRegistry::resolve (const std::string& token) const
{
    const std::scoped_lock guard (lock);
    const auto found = pathsByToken.find (token);
    return found != pathsByToken.end() ? cb::pathFromUtf8 (found->second) : fs::path();
}

bool ModuleRecord::architectureSupported() const
{
    // Nothing read means nothing to object to. A module we could not identify is offered and
    // allowed to fail honestly at load time, which is better than hiding a working plug-in.
    // The same reading applies from the other side: a host build whose own architecture this
    // code does not recognise must not conclude that every plug-in is wrong.
    const auto host = PluginCatalog::hostArchitecture();
    if (architectures.empty() || host.empty())
        return true;

    return txt::contains (architectures, host);
}

std::string ModuleRecord::unavailableReason() const
{
    if (missing)
        return "not where it was last seen";

    if (quarantined)
        return ! lastFailureReason.empty() ? "quarantined (" + lastFailureReason + ")"
                                           : std::string ("quarantined");

    if (! architectureSupported())
        return "built for " + txt::join (architectures, ", ") + ", this host is "
                 + PluginCatalog::hostArchitecture();

    return {};
}

bool PluginCatalog::loadFrom (const fs::path& file)
{
    modules.clear();
    baselineModules.clear();
    baselinePath = pathText (file);
    baselineText.clear();
    hasFileBaseline = true;
    std::error_code fileError;
    baselineFileExisted = fs::is_regular_file (file, fileError);
    saveBlocked = false;
    saveFailure = SaveFailure::none;

    if (! baselineFileExisted)
        return true;

    const auto text = loadFileAsString (file);
    const auto parsed = text.empty() ? cv::Value() : fromJson (text);
    if (text.empty() || ! parsed.isObject())
    {
        saveBlocked = true;
        return false;
    }

    const auto version = intOf (propOr (parsed, "version", 1));
    if (version > 1)
    {
        saveBlocked = true;
        saveFailure = SaveFailure::newerSchema;
        return false;
    }

    const auto& storedModules = prop (parsed, "modules");
    const auto* arr = arrayOf (storedModules);
    if (arr == nullptr)
    {
        saveBlocked = true;
        return false;
    }

    for (const auto& m : *arr)
    {
        ModuleRecord rec;
        rec.path              = textOf (prop (m, "path"));
        rec.fingerprint       = textOf (prop (m, "fingerprint"));
        rec.lastScanned       = textOf (prop (m, "lastScanned"));
        rec.missing           = boolOf (propOr (m, "missing", false));
        rec.quarantined       = boolOf (propOr (m, "quarantined", false));
        rec.failureCount      = intOf  (propOr (m, "failureCount", 0));
        rec.lastFailureReason = textOf (prop (m, "lastFailureReason"));

        if (const auto* archs = arrayOf (prop (m, "architectures")))
            for (const auto& a : *archs)
                txt::addIfNotAlreadyThere (rec.architectures, textOf (a));

        if (const auto* classes = arrayOf (prop (m, "classes")))
            for (const auto& c : *classes)
                rec.classes.push_back (classFromVar (c));

        if (! rec.path.empty())
            modules.push_back (std::move (rec));
    }

    baselineModules = modules;
    baselineText = text;
    return true;
}

namespace
{
cv::Value moduleToVar (const ModuleRecord& rec)
{
    cv::Object obj;
    obj.set ("path",              rec.path);
    obj.set ("fingerprint",       rec.fingerprint);
    obj.set ("lastScanned",       rec.lastScanned);
    obj.set ("missing",           rec.missing);
    obj.set ("quarantined",       rec.quarantined);
    obj.set ("failureCount",      rec.failureCount);
    obj.set ("lastFailureReason", rec.lastFailureReason);

    cv::Array archVars;
    for (const auto& a : rec.architectures)
        archVars.push_back (a);
    obj.set ("architectures", std::move (archVars));

    cv::Array classVars;
    for (const auto& c : rec.classes)
        classVars.push_back (classToVar (c));
    obj.set ("classes", std::move (classVars));
    return cv::Value (std::move (obj));
}

std::string catalogText (const std::vector<ModuleRecord>& records)
{
    cv::Array moduleVars;
    for (const auto& rec : records)
        moduleVars.push_back (moduleToVar (rec));
    cv::Object root;
    root.set ("version", 1);
    root.set ("modules", std::move (moduleVars));
    cv::WriteOptions options;
    options.pretty = true;
    options.nonFinite = cv::WriteOptions::NonFinite::null;
    return cv::write (cv::Value (std::move (root)), options);
}

std::string moduleKey (std::string path)
{
    path = txt::replaceCharacter (path, '\\', '/');
    while (txt::endsWith (path, '/')) path = txt::dropLastCharacters (path, 1);
   #if defined (_WIN32) || defined (__APPLE__)
    path = txt::toLowerCase (path);
   #endif
    return path;
}

const ModuleRecord* findRecord (const std::vector<ModuleRecord>& records, const std::string& path)
{
    const auto key = moduleKey (path);
    for (const auto& record : records)
        if (moduleKey (record.path) == key)
            return &record;
    return nullptr;
}

ModuleRecord* findRecord (std::vector<ModuleRecord>& records, const std::string& path)
{
    const auto key = moduleKey (path);
    for (auto& record : records)
        if (moduleKey (record.path) == key)
            return &record;
    return nullptr;
}

bool sameModule (const ModuleRecord& a, const ModuleRecord& b)
{
    return toJson (moduleToVar (a)) == toJson (moduleToVar (b));
}

void mergeChangedModule (std::vector<ModuleRecord>& disk, const ModuleRecord& current,
                         const ModuleRecord* baseline)
{
    auto* target = findRecord (disk, current.path);
    if (target == nullptr)
    {
        disk.push_back (current);
        return;
    }

    const bool scanChanged = baseline == nullptr || current.lastScanned != baseline->lastScanned;
    const bool diskFailureChanged = baseline == nullptr
                                      ? target->failureCount > 0 || target->quarantined
                                      : target->failureCount != baseline->failureCount
                                          || target->quarantined != baseline->quarantined;
    if (scanChanged && (target->lastScanned.empty()
                         || current.lastScanned.compare (target->lastScanned) >= 0))
    {
        target->path = current.path;
        target->fingerprint = current.fingerprint;
        target->lastScanned = current.lastScanned;
        target->missing = current.missing;
        target->classes = current.classes;
        if (! diskFailureChanged)
        {
            target->quarantined = current.quarantined;
            target->failureCount = current.failureCount;
            target->lastFailureReason = current.lastFailureReason;
        }
    }

    if (baseline == nullptr || current.architectures != baseline->architectures)
        target->architectures = current.architectures;
    if (baseline == nullptr || current.missing != baseline->missing)
        target->missing = current.missing;

    const int baselineFailures = baseline != nullptr ? baseline->failureCount : 0;
    if (current.failureCount > baselineFailures)
    {
        target->failureCount += current.failureCount - baselineFailures;
        target->fingerprint = current.fingerprint;
        target->missing = false;
        target->lastFailureReason = current.lastFailureReason;
        target->quarantined = target->quarantined || current.quarantined;
    }

    // A falling failure count without a new scan is the explicit clear-quarantine command.
    // It is the only stale operation allowed to clear a quarantine written by another instance.
    const bool explicitClear = baseline != nullptr && baseline->quarantined
                                && ! current.quarantined && ! scanChanged;
    if (explicitClear)
    {
        target->quarantined = false;
        target->failureCount = 0;
        target->lastFailureReason.clear();
        target->fingerprint.clear();
    }
}
}

bool PluginCatalog::saveTo (const fs::path& file)
{
    if (saveBlocked)
    {
        if (saveFailure != SaveFailure::newerSchema)
            saveFailure = SaveFailure::unreadableSource;
        return false;
    }

    static std::mutex inProcessSaveMutex;
    const std::scoped_lock inProcessLock (inProcessSaveMutex);

    auto lockPath = pathText (file);
   #if defined (_WIN32)
    lockPath = txt::toLowerCase (lockPath);
   #endif
    cb::ProcessLock processLock ("HoSTagePluginCatalog-" + workerHashHex (lockPath));
    if (! processLock.enter (1000))
    {
        saveFailure = SaveFailure::lockUnavailable;
        return false;
    }
    // ported: the lock lets go when processLock goes, which is what the old Unlock guard did.

    std::vector<ModuleRecord> merged;
    std::error_code fileError;
    const bool existsNow = fs::is_regular_file (file, fileError);
    const auto textNow = existsNow ? loadFileAsString (file) : std::string();
    const bool sameBaseline = hasFileBaseline && baselinePath == pathText (file)
                              && existsNow == baselineFileExisted
                              && (! existsNow || textNow == baselineText);

    if (sameBaseline)
    {
        merged = modules;
    }
    else if (existsNow)
    {
        PluginCatalog disk;
        if (! disk.loadFrom (file))
        {
            saveFailure = disk.lastSaveFailure() == SaveFailure::newerSchema
                            ? SaveFailure::newerSchema : SaveFailure::unreadableSource;
            return false;
        }
        merged = disk.modules;
        for (const auto& current : modules)
        {
            const auto* baseline = findRecord (baselineModules, current.path);
            if (baseline == nullptr || ! sameModule (current, *baseline))
                mergeChangedModule (merged, current, baseline);
        }
    }
    else
    {
        merged = modules;
    }

    std::error_code directoryError;
    if (file.has_parent_path())
        fs::create_directories (file.parent_path(), directoryError);
    if (file.has_parent_path() && ! fs::is_directory (file.parent_path(), directoryError))
    {
        saveFailure = SaveFailure::writeFailed;
        return false;
    }

    const auto text = catalogText (merged);
    if (! writeTextAtomically (file, text))
    {
        saveFailure = SaveFailure::writeFailed;
        return false;
    }

    modules = merged;
    baselineModules = modules;
    baselinePath = pathText (file);
    baselineText = text;
    hasFileBaseline = true;
    baselineFileExisted = true;
    saveFailure = SaveFailure::none;
    return true;
}

void PluginCatalog::commitScanResult (const ModuleScanResult& result, std::int64_t whenMs)
{
    auto* rec = find (result.modulePath);
    if (rec == nullptr)
    {
        modules.push_back (ModuleRecord());
        rec = &modules.back();
        rec->path = result.modulePath;
    }

    rec->fingerprint       = result.fingerprint;
    rec->lastScanned       = cb::iso8601 (whenMs, true);
    rec->missing           = false;
    rec->quarantined       = false;
    rec->failureCount      = 0;
    rec->lastFailureReason = {};
    rec->classes           = result.classes;
}

void PluginCatalog::recordFailure (const std::string& modulePath,
                                   const std::string& fingerprint,
                                   const std::string& reason,
                                   bool quarantineNow)
{
    auto* rec = find (modulePath);
    if (rec == nullptr)
    {
        modules.push_back (ModuleRecord());
        rec = &modules.back();
        rec->path = modulePath;
    }

    rec->fingerprint = fingerprint;
    rec->missing     = false;
    rec->failureCount += 1;
    rec->lastFailureReason = reason;
    if (quarantineNow)
        rec->quarantined = true;
}

void PluginCatalog::recordArchitectures (const std::string& modulePath,
                                         const StringList& architectures)
{
    auto* rec = find (modulePath);
    if (rec == nullptr)
    {
        // First sighting. A module the browser will refuse still belongs in the catalogue —
        // "it is not in the list" with no record anywhere is the unanswerable support question.
        modules.push_back (ModuleRecord());
        rec = &modules.back();
        rec->path = modulePath;
    }

    rec->architectures = architectures;
}

void PluginCatalog::clearQuarantine (const std::string& modulePath)
{
    if (auto* rec = find (modulePath))
    {
        rec->quarantined = false;
        rec->failureCount = 0;
        rec->lastFailureReason = {};
        // The stored fingerprint is from the failed pass; keeping it would let needsRescan
        // call the module "unchanged" and the manual retry would never actually run.
        rec->fingerprint = {};
    }
}

bool PluginCatalog::needsRescan (const std::string& modulePath,
                                 const std::string& currentFingerprint) const
{
    const auto* rec = findModule (modulePath);

    if (rec == nullptr)
        return true;

    if (rec->quarantined)
        return false;

    // The worker cannot load what this host cannot load. Scanning anyway costs a process
    // launch and comes back as a failure that reads like a broken plug-in.
    if (! rec->architectureSupported())
        return false;

    if (rec->missing)
        return true;

    // A module whose last pass failed is retried on every pass until it succeeds or the
    // failures reach quarantine — an unchanged fingerprint must not freeze a transient
    // failure (a licence dialog, a busy file) into a permanent one.
    if (rec->failureCount > 0)
        return true;

    return rec->fingerprint != currentFingerprint;
}

void PluginCatalog::markMissingExcept (const StringList& presentPaths)
{
    // By the key every lookup uses (findRecord): a path spelt with the other slash, or in another
    // case where case does not count, is the same module, and was marked missing while present.
    std::set<std::string> present;
    for (const auto& path : presentPaths)
        present.insert (moduleKey (path));
    for (auto& rec : modules)
        rec.missing = ! present.contains (moduleKey (rec.path));
}

const ModuleRecord* PluginCatalog::findModule (const std::string& modulePath) const
{
    return findRecord (modules, modulePath);
}

ModuleRecord* PluginCatalog::find (const std::string& modulePath)
{
    return findRecord (modules, modulePath);
}

std::vector<PluginClassRecord> PluginCatalog::instrumentClasses() const
{
    std::vector<PluginClassRecord> out;
    std::set<std::string> seen;

    // One entry per ceId: the same class reached through two modules (an LV2 bundle found in two
    // scan folders has one URI, so one ceId) is one plug-in to the browser, which keys on it.
    for (const auto& rec : modules)
    {
        if (! rec.unavailableReason().empty())
            continue;

        for (const auto& c : rec.classes)
            if (c.isInstrument && seen.insert (c.ceId).second)
                out.push_back (c);
    }

    return out;
}

std::vector<PluginClassRecord> PluginCatalog::effectClasses() const
{
    std::vector<PluginClassRecord> out;
    std::set<std::string> seen;

    for (const auto& rec : modules)
    {
        if (! rec.unavailableReason().empty())
            continue;

        for (const auto& c : rec.classes)
            if (! c.isInstrument && seen.insert (c.ceId).second)
                out.push_back (c);
    }

    return out;
}

std::string PluginCatalog::fingerprintFor (const fs::path& moduleFileOrBundle)
{
    std::string accumulated;
    std::error_code error;

    if (fs::is_regular_file (moduleFileOrBundle, error))
    {
        accumulated += std::to_string (fs::file_size (moduleFileOrBundle, error)) + '|'
                     + std::to_string (modificationStamp (moduleFileOrBundle));
    }
    else if (fs::is_directory (moduleFileOrBundle, error))
    {
        // Deterministic order: the iterator's order is filesystem-dependent, so collect and
        // sort by relative path before hashing.
        StringList lines;

        for (fs::recursive_directory_iterator it (moduleFileOrBundle, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
        {
            const auto f = it->path();
            std::error_code fileError;
            if (! fs::is_regular_file (f, fileError))
                continue;

            lines.push_back (txt::replaceCharacter (pathText (f.lexically_relative (moduleFileOrBundle)), '\\', '/')
                             + "|" + std::to_string (fs::file_size (f, fileError))
                             + "|" + std::to_string (modificationStamp (f)));
        }

        std::sort (lines.begin(), lines.end());
        accumulated = txt::join (lines, "\n");
    }
    else
    {
        return {};
    }

    // A 64-bit hash rather than a cryptographic digest: this is change detection, not integrity.
    // (ported: the old framework's string hash; FNV-1a 64 now, WorkerHash.h.)
    return workerHashHex (accumulated);
}

StringList PluginCatalog::architecturesOf (const fs::path& moduleFileOrBundle)
{
    StringList found;
    std::error_code error;

    if (fs::is_directory (moduleFileOrBundle, error))
    {
        // A bundle. The slice directories under Contents are the declaration; the binaries in
        // them are the confirmation, and a directory with nothing in it declares nothing.
        const auto contents = moduleFileOrBundle / "Contents";
        if (! fs::is_directory (contents, error))
            return found;

        for (fs::directory_iterator it (contents, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
        {
            std::error_code entryError;
            if (! it->is_directory (entryError))
                continue;
            const auto slice = it->path();
            if (! containsSubDirectories (slice) && childFiles (slice).empty())
                continue;

            auto arch = architectureFromSliceDirectory (pathText (slice.filename()));

            // macOS spells its slice "MacOS" and puts a fat binary inside, so read the binary.
            if (arch.empty())
                for (const auto& binary : childFiles (slice))
                    for (const auto& binaryArch : binaryArchitectures (binary))
                        txt::addIfNotAlreadyThere (found, binaryArch);

            if (! arch.empty())
                txt::addIfNotAlreadyThere (found, arch);
        }

        return found;
    }

    for (const auto& arch : binaryArchitectures (moduleFileOrBundle))
        txt::addIfNotAlreadyThere (found, arch);

    return found;
}

std::string PluginCatalog::hostArchitecture()
{
   #if defined (__aarch64__) || defined (_M_ARM64)
    return "arm64";
   #elif defined (__x86_64__) || defined (_M_X64)
    return "x86_64";
   #elif defined (__i386__) || defined (_M_IX86)
    return "x86";
   #else
    // Unknown host architecture makes architectureSupported() compare against something no
    // module declares, which would hide every plug-in. Returning empty is the safe reading:
    // ModuleRecord treats an unmatched host the same way it treats an unread module.
    return {};
   #endif
}

} // namespace conspire::host
