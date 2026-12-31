#pragma once

#include "HostTypes.h"
#include <algorithm>
#include <map>
#include <mutex>

// SessionRecovery — what §17.3 asks a session to maintain, and what to do with it after a crash.
//
// The baseline's list is short and every item on it earns its place:
//
//   Last explicitly saved session      session-performance.json, since Stage 1.
//   Rolling recovery snapshots         session-revisions/, since Stage 5.
//   Last-known-good snapshot           HERE.
//   Pending risky-operation marker     HERE.
//   Plug-in state hashes               beside each state blob, in the manifest.
//
// The first two already existed and neither is a recovery story on its own. The rolling
// revisions are minutes apart and say nothing about whether the rig in them ever ran; the last
// saved session is the one that was live when the process died, which — after a crash — is
// precisely the state under suspicion. Recovering to it is recovering to the crash.
//
// LAST-KNOWN-GOOD is the missing piece: a copy taken when the product has actually proved the
// rig, meaning the restore completed with everything resolved and nothing refused. That is a
// state somebody can be returned to.
//
// THE RISKY-OPERATION MARKER answers §17.3's third recovery step, "identify the last
// operation". The active-hosting marker already names the MODULE that was live; this names
// what the product was DOING — restoring a session, loading an instrument into a part,
// replacing one. A crash during a restore and a crash while adding one plug-in look identical
// in a log and call for different repairs.
//
// THE CRASHED STATE IS PRESERVED, not overwritten (§17.3 step 4). The first save of the new
// run would otherwise destroy the only copy of the state that produced the crash, which is the
// one file a diagnosis needs.
//
// What this deliberately does NOT do: decide anything. It records, preserves and reports. Which
// plug-in is skipped on the way back up is SafeMode's business, and whether to restore from the
// last-known-good at all is the user's.
//
// The standard library only.

namespace conspire::host
{

class SessionRecovery
{
public:
    explicit SessionRecovery (fs::path dataDirectoryToUse)
        : dataDirectory (std::move (dataDirectoryToUse))
    {
    }

    /** What the last run was doing when it stopped, and what is available to go back to. */
    struct Report
    {
        /** True when a marker was still on disk at startup: the last run did not finish what
            it started. Not the same as "crashed" — a kill, a power cut and a hang all land
            here, and none of them is a plug-in's fault by itself. */
        bool interrupted = false;
        std::string lastOperation;         // "restoreSession", "loadInstrument", "loadEffect"
        std::string lastOperationDetail;   // the plug-in or part it was working on
        std::string preservedStateFile;    // where the state live at the interruption was kept
        std::string lastKnownGoodAt;       // ISO 8601, empty when there is none
        bool hasLastKnownGood = false;

        bool anythingToReport() const { return interrupted || hasLastKnownGood; }
    };

    /** Names what is about to happen, in case it does not finish. Cheap enough to call around
        every plug-in load: one small file write, and the alternative is not knowing. */
    std::uint64_t beginOperation (const std::string& kind, const std::string& detail) const
    {
        std::error_code error;
        fs::create_directories (dataDirectory, error);
        cv::Value obj = cv::Object { { "kind", kind }, { "detail", detail }, { "at", cb::iso8601 (cb::nowMs(), true) } };
        const std::scoped_lock lock (operationMutex);
        const auto id = ++nextOperation;
        operations.emplace (id, std::move (obj));
        writeOperations();
        return id;
    }

    /** It finished. Nothing that happens from here is attributable to that operation. */
    void endOperation (std::uint64_t id) const
    {
        const std::scoped_lock lock (operationMutex);
        if (operations.erase (id)) writeOperations();
    }

    /** Call once at startup, before anything is loaded or saved. Consumes the marker and, when
        one was there, preserves a copy of the session file that was live at the time — the
        first save of this run would otherwise be the end of the only evidence.

        `liveSessionFile` may not exist (a first run, or a wrapper whose state arrives from the
        host); an interruption is still reported, without a preserved file. */
    Report consumeAtStartup (const fs::path& liveSessionFile)
    {
        Report report;
        std::error_code error;

        const auto marker = operationMarkerFile();
        if (fs::is_regular_file (marker, error))
        {
            const auto stored = fromJson (loadFileAsString (marker));
            fs::remove (marker, error);

            report.interrupted = true;
            report.lastOperation = textOf (prop (stored, "kind"));
            report.lastOperationDetail = textOf (prop (stored, "detail"));

            if (fs::is_regular_file (liveSessionFile, error))
            {
                const auto directory = crashStateDirectory();
                fs::create_directories (directory, error);

                const auto now = cb::nowMs();
                const auto stamp = cb::formatted (now, "%Y%m%d-%H%M%S")
                                     + "-" + txt::paddedLeft (std::to_string (now % 1000), '0', 3);
                const auto preserved = nonexistentSibling (directory / ("session-at-" + stamp + ".json"));

                if (fs::copy_file (liveSessionFile, preserved, error))
                    report.preservedStateFile = pathText (preserved);

                pruneCrashStates();
            }
        }

        if (const auto good = lastKnownGoodFile(); fs::is_regular_file (good, error))
        {
            report.hasLastKnownGood = true;
            report.lastKnownGoodAt = cb::modifiedTimeIso (good).value_or (std::string());
        }

        currentReport = report;
        return report;
    }

    /** The product has proved this rig: the restore completed, everything resolved, nothing
        was refused. Only then is a state worth going back to. */
    void markKnownGood (const fs::path& liveSessionFile) const
    {
        std::error_code error;
        if (! fs::is_regular_file (liveSessionFile, error))
            return;

        fs::create_directories (dataDirectory, error);
        fs::copy_file (liveSessionFile, lastKnownGoodFile(), fs::copy_options::overwrite_existing, error);
    }

    Report lastReport() const   { return currentReport; }

    /** The user has seen it. Clears the interruption half only — the last-known-good is a
        standing offer, not a notification. */
    void acknowledgeReport()
    {
        currentReport.interrupted = false;
        currentReport.lastOperation = {};
        currentReport.lastOperationDetail = {};
        currentReport.preservedStateFile = {};
    }

    fs::path operationMarkerFile() const { return dataDirectory / "operation.marker"; }
    fs::path lastKnownGoodFile() const   { return dataDirectory / "session-last-known-good.json"; }
    fs::path crashStateDirectory() const { return dataDirectory / "crash-state"; }

    /** A stable digest of a state blob, for "is this the state that was saved". Change
        detection and corruption detection, not integrity against a determined attacker —
        the standard library is the whole dependency budget here, exactly as for module
        fingerprints.

        Ported: 64-bit FNV-1a of the text's bytes, in hex, then "-" and the length. The old
        build's digests used another hash, so a session saved by it reads as changed once. */
    static std::string hashState (const std::string& base64State)
    {
        if (base64State.empty())
            return {};

        std::uint64_t hash = 14695981039346656037ull;
        for (const auto c : base64State)
        {
            hash ^= static_cast<std::uint8_t> (c);
            hash *= 1099511628211ull;
        }
        return txt::toHexString (static_cast<long long> (hash)) + "-" + std::to_string (base64State.size());
    }

    /** RAII around beginOperation/endOperation, so an early return cannot leave a marker
        behind and make the next start report an interruption that never happened. */
    class ScopedOperation
    {
    public:
        ScopedOperation (const SessionRecovery* ownerToUse, const std::string& kind,
                         const std::string& detail)
            : owner (ownerToUse)
        {
            if (owner != nullptr)
                token = owner->beginOperation (kind, detail);
        }

        ~ScopedOperation()
        {
            if (owner != nullptr)
                owner->endOperation (token);
        }

        ScopedOperation (const ScopedOperation&) = delete;
        ScopedOperation& operator= (const ScopedOperation&) = delete;

    private:
        const SessionRecovery* owner;
        std::uint64_t token = 0;
    };

    /** `file`, or "name (2).ext", "name (3).ext"... beside it: the first that does not exist. */
    static fs::path nonexistentSibling (const fs::path& file)
    {
        std::error_code error;
        if (! fs::exists (file, error))
            return file;
        const auto stem = cb::utf8FromPath (file.stem());
        const auto extension = cb::utf8FromPath (file.extension());
        for (int n = 2;; ++n)
        {
            auto candidate = file.parent_path() / cb::pathFromUtf8 (stem + " (" + std::to_string (n) + ")" + extension);
            if (! fs::exists (candidate, error))
                return candidate;
        }
    }

private:
    /** A crash a week for a year is 52 copies of a rig nobody will read. Keep the recent ones;
        they are what a support bundle carries. */
    void pruneCrashStates() const
    {
        constexpr int maxPreserved = 8;

        std::vector<fs::path> preserved;
        std::error_code error;
        for (fs::directory_iterator it (crashStateDirectory(), error), end; ! error && it != end; it.increment (error))
            if (it->is_regular_file (error) && cb::lowerExtension (it->path()) == ".json")
                preserved.push_back (it->path());
        std::sort (preserved.begin(), preserved.end());   // stamped names sort chronologically

        for (int i = 0; i < (int) preserved.size() - maxPreserved; ++i)
            fs::remove (preserved[(size_t) i], error);
    }

    void writeOperations() const
    {
        if (operations.empty())
        {
            std::error_code error;
            fs::remove (operationMarkerFile(), error);
            return;
        }
        auto document = operations.rbegin()->second;   // a cv::Value is a value: this is a copy
        cv::Array pending;
        for (const auto& entry : operations) pending.push_back (entry.second);
        if (auto* object = objectOf (document)) object->set ("pending", std::move (pending));
        (void) writeTextAtomically (operationMarkerFile(), toJson (document));
    }

    mutable std::mutex operationMutex;
    mutable std::uint64_t nextOperation = 0;
    mutable std::map<std::uint64_t, cv::Value> operations;
    fs::path dataDirectory;
    Report currentReport;
};

} // namespace conspire::host
