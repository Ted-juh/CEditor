#pragma once

#include "HostTypes.h"
#include <map>
#include <mutex>

// ActiveHostingMarker — startup evidence beside live failover, not process isolation.
//
// Scanning already has a dead-man marker (PluginScannerCoordinator) that names the module on
// the plate when a scan died; ACTIVE hosting needs the same evidence when failure happens
// outside a recoverable C++ exception. This writes that marker around instantiation and the
// first moments of a live plug-in's life, and reads it back at the next start.
//
// What it produces is a count per module: "this one was live when we died, three times". That
// is the field data §18.9.8 asks for. It is also immediately useful on its own — the same
// safe-startup story scanning already has — which is why it is not speculative work.
//
// What it deliberately does NOT do: move processing out of process, forward editors, or
// recover state across a boundary. Those belong to the live worker/proxy described in
// docs/design/plugin-process-isolation.md. Until that exists, this marker remains the fallback
// for failures that terminate the entire host rather than reaching GuardedPluginProcessor.

namespace conspire::host
{

class ActiveHostingMarker
{
public:
    /** `dataDirectory` is the product's per-user directory — the same one the catalogue and
        the scanner's marker live in. */
    explicit ActiveHostingMarker (fs::path dataDirectoryToUse)
        : dataDirectory (std::move (dataDirectoryToUse))
    {
    }

    /** Called immediately before a plug-in is instantiated or first prepared: from here until
        clear(), an abnormal termination is attributable to this module. */
    std::uint64_t markActive (const std::string& modulePath, const std::string& displayName)
    {
        if (modulePath.empty())
            return 0;

        std::error_code error;
        fs::create_directories (dataDirectory, error);
        cv::Value marker = cv::Object { { "modulePath", modulePath }, { "name", displayName },
                                        { "at", (long long) cb::nowMs() } };
        const std::scoped_lock lock (mutex);
        const auto id = ++nextId;
        active.emplace (id, std::move (marker));
        writeActive();
        return id;
    }

    void clear (std::uint64_t id)
    {
        const std::scoped_lock lock (mutex);
        if (active.erase (id)) writeActive();
    }

    struct Incident
    {
        std::string modulePath;
        std::string name;
        int count = 0;
    };

    /** Reads any marker left by a previous run, folds it into the incident log, and clears
        it. Returns the incident just recorded, or an empty modulePath when the last run
        ended cleanly. Call once at startup, before anything loads. */
    Incident consumePendingIncident()
    {
        const std::scoped_lock lock (mutex);
        active.clear();
        Incident incident;

        const auto marker = markerFile();
        std::error_code error;
        if (! fs::is_regular_file (marker, error))
            return incident;

        const auto stored = fromJson (loadFileAsString (marker));
        fs::remove (marker, error);

        incident.modulePath = textOf (prop (stored, "modulePath"));
        incident.name = textOf (prop (stored, "name"));
        if (incident.modulePath.empty())
            return incident;

        auto log = loadLog();
        bool found = false;
        for (auto& entry : log)
            if (entry.modulePath == incident.modulePath)
            {
                ++entry.count;
                incident.count = entry.count;
                found = true;
                break;
            }

        if (! found)
        {
            incident.count = 1;
            log.push_back ({ incident.modulePath, incident.name, 1 });
        }

        saveLog (log);
        return incident;
    }

    /** Everything recorded so far — the evidence a decision about isolation would rest on. */
    std::vector<Incident> incidents() const { return loadLog(); }

    void clearIncidents() const { std::error_code error; fs::remove (logFile(), error); }

    fs::path markerFile() const { return dataDirectory / "active-hosting.marker"; }
    fs::path logFile() const    { return dataDirectory / "active-hosting-log.json"; }

private:
    std::vector<Incident> loadLog() const
    {
        std::vector<Incident> log;
        const auto stored = fromJson (loadFileAsString (logFile()));
        if (const auto* entries = arrayOf (prop (stored, "incidents")))
            for (const auto& entry : *entries)
                log.push_back ({ textOf (prop (entry, "modulePath")),
                                 textOf (prop (entry, "name")),
                                 std::max (1, intOf (propOr (entry, "count", 1))) });
        return log;
    }

    void saveLog (const std::vector<Incident>& log) const
    {
        cv::Array entries;
        for (const auto& entry : log)
            entries.push_back (cv::Object { { "modulePath", entry.modulePath }, { "name", entry.name },
                                            { "count", entry.count } });

        (void) writeTextAtomically (logFile(), toJson (cv::Object { { "incidents", std::move (entries) } }));
    }

    void writeActive() const
    {
        std::error_code error;
        if (active.empty()) fs::remove (markerFile(), error);
        else (void) writeTextAtomically (markerFile(), toJson (active.rbegin()->second));
    }

    std::mutex mutex;
    std::uint64_t nextId = 0;
    std::map<std::uint64_t, cv::Value> active;
    fs::path dataDirectory;
};

} // namespace conspire::host
