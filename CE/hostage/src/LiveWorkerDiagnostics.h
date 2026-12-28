#pragma once

#include "HostTypes.h"
#include "WorkerHash.h"

#include <cb/ProcessLock.h>

#include <fstream>

// A deliberately small, host-side diagnostic trail for disposable live plug-in workers.
// Nothing here is called from the audio callback. The file contains lifecycle/error metadata,
// never opaque plug-in state or parameter values, and rotates at a fixed size so a crash loop
// cannot consume the user's disk. The support bundle names both files explicitly.
//
// ported: the lock's name hashes the path with FNV-1a 64 (WorkerHash.h); the lines are the same
// JSON objects as before.

namespace conspire::host
{

class LiveWorkerDiagnostics
{
public:
    static fs::path currentFile (const fs::path& dataDirectory)
    {
        return dataDirectory / "logs" / "live-worker-events.jsonl";
    }

    static fs::path previousFile (const fs::path& dataDirectory)
    {
        return dataDirectory / "logs" / "live-worker-events.previous.jsonl";
    }

    static std::vector<fs::path> supportFiles (const fs::path& dataDirectory)
    {
        std::vector<fs::path> files;
        files.push_back (currentFile (dataDirectory));
        files.push_back (previousFile (dataDirectory));
        return files;
    }

    static void append (const fs::path& file, const std::string& event,
                        std::uint32_t generation, const std::string& pluginName = {},
                        const std::string& detail = {})
    {
        if (file.empty() || event.empty())
            return;

        // The same product can run as a standalone and several VST3 instances. Serialise their
        // writes across processes; a diagnostic must not become the failure it is describing.
        cb::ProcessLock processLock ("HostageLiveWorkerLog-" + workerHashHex (pathText (file)));
        if (! processLock.enter (100))
            return;

        std::error_code error;
        fs::create_directories (file.parent_path(), error);

        cv::Object object;
        object.set ("at", cb::iso8601 (cb::nowMs(), true));
        object.set ("event", firstCharacters (event, 96));
        object.set ("generation", static_cast<long long> (generation));
        if (! pluginName.empty())
            object.set ("plugin", firstCharacters (pluginName, 256));
        if (! detail.empty())
            object.set ("detail", firstCharacters (detail, 2048));

        const auto line = toJson (cv::Value (std::move (object))) + "\n";
        constexpr std::int64_t maximumBytes = 512 * 1024;
        std::error_code sizeError;
        if (fs::is_regular_file (file, sizeError)
            && static_cast<std::int64_t> (fs::file_size (file, sizeError)) + static_cast<std::int64_t> (line.size())
                 > maximumBytes)
        {
            auto previous = file.parent_path() / "live-worker-events.previous.jsonl";
            std::error_code moveError;
            fs::remove (previous, moveError);
            fs::rename (file, previous, moveError);
            if (moveError)
                fs::remove (file, moveError);
        }

        std::ofstream out (file, std::ios::binary | std::ios::app);
        out << line;
    }
};

} // namespace conspire::host
