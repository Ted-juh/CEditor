#include "SupportBundle.h"
#include "SessionRecovery.h"
#include "ZipWriter.h"

#include <cv/Json.h>

namespace conspire::host
{

namespace
{
    cv::Value arrayOf (const std::vector<std::string>& strings)
    {
        return list (strings);
    }

    /** The one place a session manifest's state blobs are removed. Walks arrays and objects
        rather than known key paths: the manifest has blobs in parts, in each part's insert
        chain, in the master chain and in every return chain, and a redactor written against
        today's shape is a leak waiting for tomorrow's. */
    cv::Value redact (const cv::Value& value)
    {
        if (value.isArray())
        {
            cv::Array out;
            for (const auto& element : value.asArray())
                out.push_back (redact (element));
            return out;
        }

        if (! value.isObject())
            return value;

        const auto& object = value.asObject();
        cv::Object copy;
        for (const auto& [name, property] : object)
        {
            if (name == "stateBlob")
            {
                const auto blob = textOf (property);
                copy.set ("stateBlob", "");
                copy.set ("stateBlobBytes", (int) blob.size());
                // The digest travels even when the bytes do not, so a corruption question is
                // still answerable from the bundle — it is the same digest §17.3 checks.
                if (! object.contains ("stateBlobHash"))
                    copy.set ("stateBlobHash", SessionRecovery::hashState (blob));
                continue;
            }

            copy.set (name, redact (property));
        }

        return cv::Value (std::move (copy));
    }

    std::int64_t sizeOf (const fs::path& file)
    {
        std::error_code error;
        if (! fs::is_regular_file (file, error))
            return 0;
        const auto size = fs::file_size (file, error);
        return error ? 0 : (std::int64_t) size;
    }

    bool existsAsFile (const fs::path& file)
    {
        std::error_code error;
        return fs::is_regular_file (file, error);
    }

    std::string fileName (const fs::path& file) { return pathText (file.filename()); }

    // ported: the old framework's findChildFiles (files only, not recursive, "*.json"), sorted.
    std::vector<fs::path> jsonFilesIn (const fs::path& folder)
    {
        std::vector<fs::path> found;
        std::error_code error;
        for (fs::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
            if (it->is_regular_file (error) && cb::lowerExtension (it->path()) == "json")
                found.push_back (it->path());
        std::sort (found.begin(), found.end());
        return found;
    }

    // The old framework wrote these files' JSON spread over lines; so does the port.
    std::string jsonText (const cv::Value& value)
    {
        cv::WriteOptions options;
        options.pretty = true;
        options.nonFinite = cv::WriteOptions::NonFinite::null;
        try { return cv::write (value, options); }
        catch (const std::exception&) { return "null"; }
    }
}

cv::Value SupportBundle::redactStateBlobs (const cv::Value& manifest)
{
    return redact (manifest);
}

cv::Value SupportBundle::manifestVar (const SupportBundleOptions& options) const
{
    cv::Object product;
    product.set ("name",    contents.productName);
    product.set ("version", contents.productVersion);
    product.set ("build",   contents.buildStamp);

    cv::Object machine;
    machine.set ("os",           contents.osDescription);
    machine.set ("architecture", contents.architecture);

    cv::Object devices;
    devices.set ("audio",       arrayOf (contents.audioDevices));
    devices.set ("midiInputs",  arrayOf (contents.midiInputs));
    devices.set ("midiOutputs", arrayOf (contents.midiOutputs));
    devices.set ("surfaces",    arrayOf (contents.hardwareSurfaces));

    // What the person exporting chose, recorded in the bundle itself. Whoever reads it later
    // must be able to tell "no state blobs here" from "this rack had no state".
    cv::Object choices;
    choices.set ("stateBlobsIncluded", options.includeStateBlobs);
    choices.set ("crashStatesIncluded", options.includeCrashStates);
    choices.set ("logsIncluded", options.includeLogs);
    choices.set ("workerMinidumpsIncluded", options.includeWorkerDumps);

    cv::Object root;
    root.set ("generatedAt", cb::iso8601 (cb::nowMs(), false));
    root.set ("product",     std::move (product));
    root.set ("machine",     std::move (machine));
    root.set ("devices",     std::move (devices));
    root.set ("choices",     std::move (choices));
    root.set ("collectedBy",
              "An allowlist, not a directory sweep: nothing travels unless it is named "
              "in SupportBundle.cpp. Licence files, tokens and unrelated documents are "
              "not named, so they cannot be here.");
    return cv::Value (std::move (root));
}

std::vector<SupportBundle::Entry> SupportBundle::preview (const SupportBundleOptions& options) const
{
    std::vector<Entry> entries;

    entries.push_back ({ "support-manifest.json",
                         "Product version, this machine's OS and architecture, the audio/MIDI devices "
                         "and hardware surfaces seen, and the choices made when this bundle was made.",
                         0, true, {} });

    const auto catalogFile = dataDirectory / "plugin-catalog.json";
    entries.push_back ({ "plugin-catalog.json",
                         "The plug-in scan results: every module, its classes, architecture, "
                         "quarantine state and last failure.",
                         sizeOf (catalogFile), existsAsFile (catalogFile), {} });

    const auto sessionFile = dataDirectory / "session-performance.json";
    entries.push_back ({ "session-performance.json",
                         "The rack manifest: parts, routing, mixer, patterns, scenes and which "
                         "plug-in each slot holds.",
                         sizeOf (sessionFile), existsAsFile (sessionFile),
                         options.includeStateBlobs
                           ? "state blobs INCLUDED — this carries each plug-in's own saved sound"
                           : "state blobs removed; digests and sizes kept" });

    const auto safeModeFile = dataDirectory / "safe-mode.json";
    entries.push_back ({ "safe-mode.json",
                         "Whether safe startup is on, and which plug-ins it is skipping.",
                         sizeOf (safeModeFile), existsAsFile (safeModeFile), {} });

    const auto incidentsFile = dataDirectory / "active-hosting-log.json";
    entries.push_back ({ "active-hosting-log.json",
                         "Plug-ins that were live when a previous run ended abnormally, with counts.",
                         sizeOf (incidentsFile), existsAsFile (incidentsFile), {} });

    // §17.7's "crash dumps where available". What this product has is not a minidump — it is
    // the state that was live when a run was interrupted, which is what a diagnosis of THIS
    // product actually needs. Calling it a crash dump would overstate it, so it is not.
    if (options.includeCrashStates)
    {
        const auto preserved = jsonFilesIn (dataDirectory / "crash-state");

        for (const auto& file : preserved)
            entries.push_back ({ "crash-state/" + fileName (file),
                                 "The rack manifest as it was when a run was interrupted.",
                                 sizeOf (file), true,
                                 options.includeStateBlobs ? "state blobs INCLUDED"
                                                           : "state blobs removed" });

        if (preserved.empty())
            entries.push_back ({ "crash-state/", "No interrupted runs have been recorded.", 0, false, {} });
    }

    if (options.includeLogs)
    {
        for (const auto& log : contents.logFiles)
            entries.push_back ({ "logs/" + fileName (log), "Application log.",
                                 sizeOf (log), existsAsFile (log), {} });

        if (contents.logFiles.empty())
            entries.push_back ({ "logs/", "No log files were offered by this build.", 0, false, {} });
    }

    if (contents.crashDumpFiles.empty())
    {
        entries.push_back ({ "crash-dumps/", "No live-worker minidumps have been recorded.",
                             0, false, {} });
    }
    else
    {
        for (const auto& dump : contents.crashDumpFiles)
            entries.push_back ({ "crash-dumps/" + fileName (dump),
                                 "A Windows live-worker minidump for stack and module diagnosis.",
                                 sizeOf (dump), options.includeWorkerDumps && existsAsFile (dump),
                                 options.includeWorkerDumps
                                   ? "explicitly included; may contain stack memory and local paths"
                                   : "excluded by default; may contain stack memory and local paths" });
        for (const auto& metadata : contents.crashDumpMetadataFiles)
            entries.push_back ({ "crash-dumps/" + fileName (metadata),
                                 "Build fingerprint and plug-in identity paired with a worker dump.",
                                 sizeOf (metadata), options.includeWorkerDumps && existsAsFile (metadata),
                                 options.includeWorkerDumps
                                   ? "included with its explicitly selected minidump"
                                   : "excluded with its minidump by default" });
    }

    return entries;
}

std::string SupportBundle::writeTo (const fs::path& destination,
                                    const SupportBundleOptions& options) const
{
    if (destination.empty())
        return "No destination was given for the support bundle.";

    // ported: the old framework's zip builder streamed entries it was handed; ZipWriter (ours)
    // keeps the archive in memory and it is written in one go at the end. Entries are stored,
    // not deflated.
    ZipWriter builder;
    const auto now = cb::nowMs();

    const auto addText = [&builder, now] (const std::string& name, const std::string& text)
    {
        builder.add (name, text, now);
    };

    const auto addJsonFile = [&addText, &options] (const fs::path& file, const std::string& name)
    {
        if (! existsAsFile (file))
            return;

        // A file that does not read as JSON is the evidence itself (a crash half-way through
        // writing it, say). It used to be parsed to nothing and go in as "null". But nothing
        // can be taken out of a file that cannot be read, and a session's readable part may
        // hold a plug-in's saved sound. So it goes in as it stands, under a ".raw" name, only
        // when the user chose to include state. Otherwise a note goes in its place: enough to
        // know the file was damaged, where and how badly, and how to send the file itself.
        const auto text = loadFileAsString (file);
        cv::Value parsed;
        try { parsed = cv::parse (text); }
        catch (const std::exception& problem)
        {
            if (options.includeStateBlobs)
            {
                addText (name + ".raw", text);
                return;
            }
            cv::Object note;
            note.set ("file", name);
            note.set ("damaged", true);
            note.set ("bytes", (double) text.size());
            note.set ("digest", SessionRecovery::hashState (text));
            note.set ("problem", std::string (problem.what()));
            if (const auto* where = dynamic_cast<const cv::ParseError*> (&problem))
                note.set ("readingStoppedAtByte", (double) where->offset);
            note.set ("left out because", "this file does not read as JSON, so plug-in state could not be "
                                          "removed from it. Export again with plug-in state included to send "
                                          "the file itself; it then goes in as " + name + ".raw.");
            addText (name + ".damaged.json", jsonText (cv::Value (std::move (note))));
            return;
        }
        addText (name, jsonText (options.includeStateBlobs
                                   ? parsed
                                   : SupportBundle::redactStateBlobs (parsed)));
    };

    addText ("support-manifest.json", jsonText (manifestVar (options)));

    // The catalogue carries no user content — module paths, class names, failure reasons — so
    // it travels as it is.
    if (const auto catalogFile = dataDirectory / "plugin-catalog.json";
        existsAsFile (catalogFile))
        addText ("plugin-catalog.json", loadFileAsString (catalogFile));

    addJsonFile (dataDirectory / "session-performance.json", "session-performance.json");

    for (const auto* name : { "safe-mode.json", "active-hosting-log.json" })
        if (const auto file = dataDirectory / name; existsAsFile (file))
            addText (name, loadFileAsString (file));

    if (options.includeCrashStates)
        for (const auto& file : jsonFilesIn (dataDirectory / "crash-state"))
            addJsonFile (file, "crash-state/" + fileName (file));

    if (options.includeLogs)
        for (const auto& log : contents.logFiles)
            if (existsAsFile (log))
                addText ("logs/" + fileName (log), loadFileAsString (log));

    if (options.includeWorkerDumps)
    {
        for (const auto& dump : contents.crashDumpFiles)
            if (existsAsFile (dump))
                addText ("crash-dumps/" + fileName (dump), loadFileAsString (dump));
        for (const auto& metadata : contents.crashDumpMetadataFiles)
            if (existsAsFile (metadata))
                addJsonFile (metadata, "crash-dumps/" + fileName (metadata));
    }

    std::string problem;
    const auto archive = builder.finish (problem);
    if (! problem.empty())
        return problem;

    std::error_code error;
    if (destination.has_parent_path())
        fs::create_directories (destination.parent_path(), error);

    // The write replaces a bundle already there, and only once the new one is whole: removing
    // the old one first left none at all when the write failed.
    if (! writeTextAtomically (destination, archive))
        return "Could not write the support bundle to " + pathText (destination);

    return {};
}

} // namespace conspire::host
