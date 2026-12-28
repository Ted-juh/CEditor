#pragma once

#include "HostTypes.h"

// The crash reporter writes into a fixed ring of filenames. That makes retention a hard bound
// even when many workers fail together, and lets the support bundle use an exact allowlist
// instead of sweeping a directory for anything that happens to end in .dmp.

namespace conspire::host::plugin_worker
{

class PluginWorkerCrashDumps
{
public:
    static constexpr int slotCount = 8;

    static fs::path directory (const fs::path& dataDirectory)
    {
        return dataDirectory / "crash-dumps";
    }

    static int slotFor (std::uint32_t generation, std::uint32_t processId) noexcept
    {
        return static_cast<int> ((generation ^ processId) % static_cast<std::uint32_t> (slotCount));
    }

    static fs::path slotFile (const fs::path& dumpDirectory, int slot)
    {
        const auto bounded = std::clamp (slot, 0, slotCount - 1);
        return dumpDirectory / ("live-worker-slot-" + txt::paddedLeft (std::to_string (bounded), '0', 2) + ".dmp");
    }

    static fs::path metadataFile (const fs::path& dumpDirectory, int slot)
    {
        const auto bounded = std::clamp (slot, 0, slotCount - 1);
        return dumpDirectory / ("live-worker-slot-" + txt::paddedLeft (std::to_string (bounded), '0', 2) + ".json");
    }

    static std::vector<fs::path> supportFiles (const fs::path& dataDirectory)
    {
        std::vector<fs::path> files;
        const auto dumpDirectory = directory (dataDirectory);
        for (int slot = 0; slot < slotCount; ++slot)
            if (const auto file = slotFile (dumpDirectory, slot);
                isPlainFile (file))
                files.push_back (file);
        return files;
    }

    static std::vector<fs::path> supportMetadataFiles (const fs::path& dataDirectory)
    {
        std::vector<fs::path> files;
        const auto dumpDirectory = directory (dataDirectory);
        for (int slot = 0; slot < slotCount; ++slot)
        {
            const auto dump = slotFile (dumpDirectory, slot);
            const auto metadata = metadataFile (dumpDirectory, slot);
            // A sidecar only belongs to support when its matching dump still exists. This also
            // prevents a stale JSON file from describing a slot that has failed to overwrite.
            if (isPlainFile (dump) && isPlainFile (metadata))
                files.push_back (metadata);
        }
        return files;
    }

private:
    /** A file that is there and is not a link (ported: the old existsAsFile && ! isSymbolicLink). */
    static bool isPlainFile (const fs::path& file)
    {
        std::error_code error;
        const auto status = fs::symlink_status (file, error);
        return ! error && fs::is_regular_file (status);
    }
};

} // namespace conspire::host::plugin_worker
