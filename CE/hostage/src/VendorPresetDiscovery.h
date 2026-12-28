#pragma once

#include "VendorPreset.h"
#include "Library.h"
#include "HostForward.h"   // PluginCatalog, PluginClassRecord: the worker port's, only declared here
#include "SpecialFolders.h"
#include <cl/Sha256.h>
#include <fstream>
#include <map>
#include <set>

// ported: PluginCatalog.h is not ported yet (the worker port owns it). So that this compiles
// while the catalogue is only declared, each function that reads it is a template whose type
// argument defaults to it: every caller passes a PluginCatalog or a PluginClassRecord and deduces
// it, and the body is checked against the real catalogue when it lands. Drop the template lines
// then; nothing else changes. /*CATALOG*/ marks each.

namespace conspire::host
{
namespace vendor_preset_detail
{
/** Every regular file under `folder` (all levels with `recursive`), hidden ones left out as the
    old directory iterator left them out, in the order the system lists them. ported: was the old
    framework's ranged directory iterator. `stop` ends the walk early when it answers true. */
template <typename Visit>
inline void forEachEntry (const fs::path& folder, bool recursive, bool wantDirectories, Visit&& visit)
{
    std::error_code error;
    if (! fs::is_directory (folder, error)) return;
    const auto hidden = [] (const fs::path& p) { const auto n = pathText (p.filename()); return ! n.empty() && n[0] == '.'; };
    const auto options = fs::directory_options::skip_permission_denied;
    if (recursive)
    {
        for (fs::recursive_directory_iterator it (folder, options, error), end; ! error && it != end; it.increment (error))
        {
            if (hidden (it->path())) { if (it->is_directory (error)) it.disable_recursion_pending(); continue; }
            const bool isDirectory = it->is_directory (error);
            const bool isFile = it->is_regular_file (error);
            if ((wantDirectories && isDirectory) || (! wantDirectories && isFile))
                if (! visit (it->path())) return;
        }
    }
    else
    {
        for (fs::directory_iterator it (folder, options, error), end; ! error && it != end; it.increment (error))
        {
            if (hidden (it->path())) continue;
            const bool isDirectory = it->is_directory (error);
            const bool isFile = it->is_regular_file (error);
            if ((wantDirectories && isDirectory) || (! wantDirectories && isFile))
                if (! visit (it->path())) return;
        }
    }
}

/** A folder as written, without a trailing separator, so a file's parent compares equal to it. */
inline fs::path plainFolder (fs::path folder)
{
    folder = folder.lexically_normal();
    if (! folder.has_filename() && folder.has_relative_path()) folder = folder.parent_path();
    return folder;
}

/** The old string's getHexValue64: the hex digits in the text, read in order; anything else is skipped. */
inline std::uint64_t hexValue64 (std::string_view text)
{
    std::uint64_t value = 0;
    for (const auto c : text)
    {
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        if (d >= 0) value = (value << 4) | (std::uint64_t) d;
    }
    return value;
}

/** SHA-256 of a whole file, in lower-case hex; empty when it cannot be read. */
inline std::string fileSha256 (const fs::path& file)
{
    const auto bytes = cb::readFile (file);
    return bytes.has_value() ? cl::sha256Hex (*bytes) : std::string();
}

inline std::string pathKey (const fs::path& file)
{
    auto key = pathText (file);
   #if defined (_WIN32)
    key = txt::toLowerCase (key);
   #endif
    return key;
}
}

/*CATALOG*/
template <typename Catalog = PluginCatalog>
inline auto presetCatalogueClasses (const Catalog& catalog)
{
    auto classes = catalog.instrumentClasses();
    const auto effects = catalog.effectClasses();
    classes.insert (classes.end(), effects.begin(), effects.end());
    StringList seen;
    for (int i = (int) classes.size(); --i >= 0;)
        if (classes[(size_t) i].formatName != "VST3" || txt::contains (seen, classes[(size_t) i].ceId)) classes.erase (classes.begin() + i);
        else seen.push_back (classes[(size_t) i].ceId);
    return classes;
}

/** The extension a preset folder is made of: the commonest one among its files, leaving out
    documents, pictures and installers that sit beside presets. Empty when there is none. */
inline std::string dominantPresetExtension (const fs::path& folder)
{
    static const StringList ignored { "txt", "pdf", "png", "jpg", "jpeg", "gif", "webp", "bmp",
        "svg", "ico", "md", "html", "htm", "rtf", "doc", "docx", "ini", "log", "db", "url", "lnk",
        "exe", "dll", "zip", "rar", "7z", "ds_store", "tmp", "bak" };
    std::map<std::string, int> counts;
    vendor_preset_detail::forEachEntry (folder, true, false, [&] (const fs::path& file)
    {
        const auto extension = cb::lowerExtension (file);
        if (! extension.empty() && ! txt::contains (ignored, extension)) ++counts[extension];
        return true;
    });
    std::string best;
    int most = 0;
    for (const auto& [extension, count] : counts)
        if (count > most) { best = extension; most = count; }
    return best;
}

/** Every file of one extension under a preset folder, as presets for one plug-in. The folder a
    file sits in, below the folder itself, is its category. */
template <typename ClassRecord = PluginClassRecord>   /*CATALOG*/
inline std::vector<LibraryRecord> discoverStateFiles (const fs::path& folderToRead, const std::string& extension,
                                                    const ClassRecord& plugin,
                                                    std::function<bool()> cancelled = {})
{
    std::vector<LibraryRecord> records;
    const auto folder = vendor_preset_detail::plainFolder (folderToRead);
    if (! fs::is_directory (folder) || extension.empty()) return records;
    vendor_preset_detail::forEachEntry (folder, true, false, [&] (const fs::path& file)
    {
        if (cancelled != nullptr && cancelled()) return false;
        if (cb::lowerExtension (file) != txt::toLowerCase (extension)) return true;
        std::error_code error;
        const auto size = fs::file_size (file, error);
        if (error || size == 0 || size > 64 * 1024 * 1024) return true;
        LibraryRecord record;
        record.type = "preset";
        record.sourceType = "stateFile";
        record.factory = true;
        record.sourceLocator = pathText (file);
        record.name = pathText (file.stem());
        record.instrument = plugin.name;
        record.manufacturer = plugin.vendor;
        record.targetCeId = plugin.ceId;
        if (file.parent_path() != folder)
            record.category = pathText (file.parent_path().filename());
        record.fingerprint = vendor_preset_detail::fileSha256 (file);
        records.push_back (std::move (record));
        return true;
    });
    return records;
}

/** Where a plug-in keeps preset files HoSTage does not read by name, if anywhere obvious: a
    folder named after the plug-in, directly under one of the usual data roots or under a folder
    named after its vendor (Documents/Sugar Bytes/Transfigure, ProgramData/Roland Cloud/TB-303).
    The answer is { path, extension, files }, or void when there is no such folder. */
template <typename ClassRecord = PluginClassRecord>   /*CATALOG*/
inline cv::Value findPresetCandidate (const ClassRecord& plugin, const std::vector<fs::path>& roots)
{
    const auto squash = [] (const std::string& text)
    {
        std::string out;
        for (const auto c : txt::toLowerCase (text))
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
        return out;
    };
    const auto name = squash (plugin.name);
    const auto vendor = squash (plugin.vendor);
    if (name.size() < 2) return {};
    cv::Value best;
    int bestFiles = 0;
    const auto consider = [&] (const fs::path& folder)
    {
        const auto extension = dominantPresetExtension (folder);
        if (extension.empty() || isNamedVendorPresetFile (fs::path ("preset." + extension))) return;
        int files = 0;
        vendor_preset_detail::forEachEntry (folder, true, false, [&] (const fs::path& file)
        {
            if (cb::lowerExtension (file) == extension) ++files;
            return true;
        });
        if (files <= bestFiles) return;
        cv::Object found;
        found.set ("path", pathText (folder));
        found.set ("extension", extension);
        found.set ("files", files);
        best = cv::Value (std::move (found));
        bestFiles = files;
    };
    for (const auto& root : roots)
    {
        if (! fs::is_directory (root)) continue;
        vendor_preset_detail::forEachEntry (root, false, true, [&] (const fs::path& folder)
        {
            const auto squashed = squash (pathText (folder.filename()));
            if (squashed == name) { consider (folder); return true; }
            if (vendor.size() >= 3 && (squashed == vendor || txt::startsWith (squashed, vendor) || txt::startsWith (vendor, squashed))
                && squashed.size() >= 3)
                vendor_preset_detail::forEachEntry (folder, false, true, [&] (const fs::path& second)
                {
                    if (squash (pathText (second.filename())) == name)
                        consider (second);
                    return true;
                });
            return true;
        });
    }
    return best;
}

template <typename Catalog = PluginCatalog>   /*CATALOG*/
inline std::vector<fs::path> vendorPresetRoots (const Catalog& catalog,
                                                const StringList& additionalPaths)
{
    std::vector<fs::path> roots;
    const auto add = [&] (const fs::path& path)
    {
        if (fs::is_directory (path) && std::find (roots.begin(), roots.end(), path) == roots.end()) roots.push_back (path);
    };
    const auto isAbsolutePath = [] (const std::string& path) { return ! path.empty() && cb::pathFromUtf8 (path).is_absolute(); };
    const auto documents = folders::userDocuments();
    const auto shared = folders::commonDocuments();
    const auto appData = folders::userApplicationData();
    for (const auto& plugin : presetCatalogueClasses (catalog))
    {
        if (plugin.formatName != "VST3") continue;
        if (plugin.name == "Surge XT" && plugin.vendor == "Surge Synth Team")
        {
            add (documents / "Surge XT");
           #if defined (__APPLE__)
            add (fs::path ("/Library/Application Support/Surge XT"));
            add (folders::userHome() / "Library/Application Support/Surge XT");
           #endif
        }
        else if (plugin.name == "Massive X" && plugin.vendor == "Native Instruments")
        {
            add (documents / "Native Instruments/User Content/Massive X");
            add (documents / "Native Instruments/Massive X");
            add (shared / "Native Instruments");
            vendor_preset_detail::forEachEntry (shared, false, true, [&] (const fs::path& folder)
            {
                if (txt::endsWithIgnoreCase (pathText (folder.filename()), " Library"))
                    add (folder);
                return true;
            });
           #if defined (_WIN32)
            const auto content = folders::windowsRegistryValue (
                "HKEY_LOCAL_MACHINE\\SOFTWARE\\Native Instruments\\Massive X Factory Library\\ContentDir");
            if (isAbsolutePath (content)) add (cb::pathFromUtf8 (content));
           #endif
        }
        else if (plugin.name == "Vanguard" && plugin.vendor == "reFX")
        {
            add (shared / "reFX/VANGUARD library");
            add (shared / "reFX/User Content");
            add (documents / "reFX");
            add (appData / "reFX/Vanguard");
        }
        else if (plugin.name == "Spire" && plugin.vendor == "Reveal Sound")
        {
            add (appData / "RevealSound/Banks");
            const auto config = fromJson (loadFileAsString (appData / "RevealSound/spire_config.json"));
            const auto workspace = textOf (prop (config, "workspace_dir"));
            if (isAbsolutePath (workspace)) add (cb::pathFromUtf8 (workspace));
            for (const auto& module : catalog.allModules())
                for (const auto& candidate : module.classes)
                    if (candidate.ceId == plugin.ceId)
                    {
                        const auto location = cb::pathFromUtf8 (module.path);
                        add (location.parent_path() / "Factory Presets");
                        if (fs::is_directory (location)) add (location / "Contents/Resources/Factory Presets");
                    }
        }
        else if ((txt::equalsIgnoreCase (plugin.name, "Zebra3") || txt::equalsIgnoreCase (plugin.name, "TyrellN6"))
                 && txt::equalsIgnoreCase (plugin.vendor, "u-he"))
        {
            const auto synth = txt::equalsIgnoreCase (plugin.name, "Zebra3") ? std::string ("Zebra3") : std::string ("TyrellN6");
            const auto addData = [&] (const fs::path& data)
            {
                add (data / cb::pathFromUtf8 ("Presets/" + synth));
                add (data / cb::pathFromUtf8 ("UserPresets/" + synth));
            };
            addData (documents / cb::pathFromUtf8 ("u-he/" + synth + ".data"));
           #if defined (_WIN32)
            // The installer permits a custom data location independently of the VST3 DLL.
            for (const auto* hive : { "HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE" })
            {
                const auto location = folders::windowsRegistryValue (
                    std::string (hive) + "\\SOFTWARE\\U-HE\\" + synth + "\\DataPath");
                if (isAbsolutePath (location)) addData (cb::pathFromUtf8 (location));
            }
           #elif defined (__APPLE__)
            add (cb::pathFromUtf8 ("/Library/Audio/Presets/u-he/" + synth));
            add (folders::userHome() / cb::pathFromUtf8 ("Library/Audio/Presets/u-he/" + synth));
           #elif defined (__linux__)
            addData (folders::userHome() / cb::pathFromUtf8 (".u-he/" + synth));
           #endif
            for (const auto& module : catalog.allModules())
                for (const auto& candidate : module.classes)
                    if (candidate.ceId == plugin.ceId)
                    {
                        const auto parent = cb::pathFromUtf8 (module.path).parent_path();
                        addData (parent / cb::pathFromUtf8 (synth + ".data"));
                        addData (parent.parent_path() / cb::pathFromUtf8 (synth + ".data"));
                    }
        }
    }
    for (const auto& path : additionalPaths)
        if (isAbsolutePath (path)) add (cb::pathFromUtf8 (path));
    return roots;
}

template <typename Catalog = PluginCatalog>   /*CATALOG*/
inline std::vector<LibraryRecord> discoverVendorPresets (const Catalog& catalog,
                                                       const std::vector<fs::path>& roots,
                                                       std::function<bool()> cancelled = {})
{
    const auto classes = presetCatalogueClasses (catalog);
    std::vector<LibraryRecord> records;
    std::set<std::string> visited;
    bool stopped = false;
    for (const auto& root : roots)
    {
        if (stopped) break;
        vendor_preset_detail::forEachEntry (root, true, false, [&] (const fs::path& file)
        {
            if (cancelled != nullptr && cancelled()) { stopped = true; return false; }
            // ported: the old iterator's wildcard "*.nksf;*.fxp;*.spf2;*.h2p", any case
            const auto extension = cb::lowerExtension (file);
            if (extension != "nksf" && extension != "fxp" && extension != "spf2" && extension != "h2p") return true;
            const auto key = vendor_preset_detail::pathKey (file);
            if (visited.count (key) != 0) return true;
            visited.insert (key);
            const auto preset = readVendorPreset (file);
            if (! preset) return true;
            const typename decltype (classes)::value_type* target = nullptr;
            for (const auto& plugin : classes)
                if (plugin.formatName == "VST3" && txt::equalsIgnoreCase (plugin.name, preset.instrument)
                    && txt::equalsIgnoreCase (plugin.vendor, preset.manufacturer))
                { target = &plugin; break; }
            if (target == nullptr) return true;
            LibraryRecord record;
            record.type = "preset";
            record.sourceType = preset.sourceType;
            record.factory = true;
            record.sourceLocator = pathText (file);
            record.name = preset.name;
            record.instrument = target->name;
            record.manufacturer = target->vendor;
            record.targetCeId = target->ceId;
            record.category = preset.category;
            record.fingerprint = vendor_preset_detail::fileSha256 (file);
            records.push_back (std::move (record));
            return true;
        });
    }
    return records;
}

template <typename Catalog = PluginCatalog>   /*CATALOG*/
inline std::vector<LibraryRecord> discoverVstPresetFiles (const Catalog& catalog,
                                                        const std::vector<fs::path>& roots,
                                                        std::function<bool()> cancelled = {})
{
    std::vector<LibraryRecord> records;
    std::set<std::string> visited;
    const auto classes = presetCatalogueClasses (catalog);
    bool stopped = false;
    for (const auto& rootToRead : roots)
    {
        if (stopped) break;
        const auto root = vendor_preset_detail::plainFolder (rootToRead);
        vendor_preset_detail::forEachEntry (root, true, false, [&] (const fs::path& file)
        {
            if (cancelled != nullptr && cancelled()) { stopped = true; return false; }
            if (cb::lowerExtension (file) != "vstpreset") return true;
            const auto key = vendor_preset_detail::pathKey (file);
            if (visited.count (key) != 0) return true;
            visited.insert (key);
            std::ifstream input (file, std::ios::binary);
            if (! input.is_open()) return true;
            char head[48] = {};
            input.read (head, sizeof (head));
            const auto header = parseVstPresetHeader (head, (size_t) input.gcount());
            if (! header.valid) return true;
            LibraryRecord record;
            record.type = "preset"; record.sourceType = "vstpreset"; record.factory = true;
            record.sourceLocator = pathText (file); record.name = pathText (file.stem());
            record.classIdHex = header.classIdHex;
            record.fingerprint = vendor_preset_detail::fileSha256 (file);
            // The old framework's uniqueId hashes the four normalised FUID words (ported: the
            // catalogue's stored description still carries it). Match this before looking at
            // folders, so renamed folders and files at the root resolve.
            std::uint32_t uid = 0;
            for (int word = 0; word < 4; ++word)
                uid = uid * 31u + static_cast<std::uint32_t> (
                    vendor_preset_detail::hexValue64 (txt::substring (header.classIdHex, word * 8, word * 8 + 8)));
            for (const auto& plugin : classes)
                if (const auto unique = vendor_preset_detail::xmlRootAttribute (plugin.descriptionXml, "uniqueId"))
                    if (uid == static_cast<std::uint32_t> (vendor_preset_detail::hexValue64 (*unique)))
                    {
                        record.instrument = plugin.name; record.manufacturer = plugin.vendor;
                        record.targetCeId = plugin.ceId; break;
                    }
            if (! record.targetCeId.empty()) { records.push_back (std::move (record)); return true; }
            if (file.parent_path() != root) record.instrument = pathText (file.parent_path().filename());
            if (file.parent_path() != root && file.parent_path().parent_path() != root)
                record.manufacturer = pathText (file.parent_path().parent_path().filename());
            for (auto folder = file.parent_path(); folder != folder.parent_path(); folder = folder.parent_path())
            {
                for (const auto& plugin : classes)
                    if (plugin.formatName == "VST3" && txt::equalsIgnoreCase (plugin.name, pathText (folder.filename())))
                    {
                        record.instrument = plugin.name; record.manufacturer = plugin.vendor;
                        record.targetCeId = plugin.ceId; break;
                    }
                if (! record.targetCeId.empty() || folder == root) break;
            }
            records.push_back (std::move (record));
            return true;
        });
    }
    return records;
}
}
