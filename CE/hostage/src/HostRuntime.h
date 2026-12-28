#pragma once
//
// HostRuntime.h — what the HoSTage program does around the service before it starts: which copy of
// HoSTage this is (hostage.json), where its data lives, where its helpers and shipped files are.
// Ported from the old HostRuntimeShared.h; serving host.html is Main.cpp's.

#include "HostService.h"
#include "HostageManifest.h"
#include "PlayerCreator.h"

#include "cb/Files.h"

#include <system_error>
#include <vector>

namespace conspire::host
{

/** The folder the program (or, for a plug-in, its module) is in. */
inline fs::path hostModuleFolder() { return cb::programFolder(); }

/** A file shipped with the program: beside it, or in a VST3 bundle's Contents/Resources. */
inline fs::path findShippedBesideProgram (const std::string& name, bool folder)
{
    const auto dir = hostModuleFolder();
    std::error_code e;
    for (const auto& candidate : { dir / name, dir.parent_path() / "Resources" / name })
        if (folder ? fs::is_directory (candidate, e) : fs::is_regular_file (candidate, e))
            return candidate;
    return {};
}

inline fs::path findFactoryPerformance() { return findShippedBesideProgram ("factory-performance.json", false); }
inline fs::path findBuiltInShows()       { return findShippedBesideProgram ("shows", true); }

inline HostageManifest readHostageManifest() { return readHostageManifestBeside (hostModuleFolder()); }

/** A helper program: beside this one, in a data folder, or in the build tree a few levels up. */
inline fs::path findHostWorkerNamed (std::string workerName, const std::vector<fs::path>& extraDirectories = {})
{
   #if defined(_WIN32)
    workerName += ".exe";
   #endif
    const auto moduleDir = hostModuleFolder();
    std::vector<fs::path> candidates { moduleDir / workerName };
    for (const auto& dir : extraDirectories)
        candidates.push_back (dir / workerName);
    auto dir = moduleDir;
    for (int i = 0; i < 4 && dir.has_parent_path() && dir.parent_path() != dir; ++i)
    {
        dir = dir.parent_path();
        candidates.push_back (dir / moduleDir.filename() / workerName);
        candidates.push_back (dir / workerName);
    }
    std::error_code e;
    for (const auto& c : candidates)
        if (fs::is_regular_file (c, e))
            return c;
    return candidates.front();
}

inline fs::path findHostScannerWorker (const std::vector<fs::path>& extra = {}) { return findHostWorkerNamed ("HoSTagePluginScanner", extra); }
inline fs::path findHostLiveWorker (const std::vector<fs::path>& extra = {})    { return findHostWorkerNamed ("HoSTagePluginWorker", extra); }

inline player::Template findPlayerTemplate (const HostageManifest& manifest, bool asPlugin)
{
    player::Template found;
    const auto module = cb::programFile();
    if (asPlugin)
    {
        // <bundle>.vst3/Contents/<platform>/<module>
        const auto bundle = module.parent_path().parent_path().parent_path();
        std::error_code e;
        if (txt::equalsIgnoreCase (pathText (bundle.extension()), ".vst3") && fs::is_directory (bundle, e))
            found.vst3Bundle = bundle;
    }
    else
    {
        found.standalone = module;
        found.vst3Bundle = player::findSiblingVst3 (module, manifest.appId);
    }
    std::error_code e;
    for (const auto& helper : { findHostScannerWorker(), findHostLiveWorker() })
        if (fs::is_regular_file (helper, e))
            found.companions.push_back (helper);
    // The page this HoSTage runs, found the way it finds it: HOSTAGE_WEB_ROOT, else the first
    // web/dist (or CE/web/dist in a checkout) with host.html, from the program's folder upwards.
    if (auto root = cb::pathFromEnvironment ("HOSTAGE_WEB_ROOT"); ! root.empty() && fs::is_regular_file (root / "host.html", e))
        found.webRoot = root;
    for (auto folder = module.parent_path(); found.webRoot.empty() && ! folder.empty(); folder = folder.parent_path())
    {
        for (const auto& candidate : { folder / "web" / "dist", folder / "CE" / "web" / "dist" })
            if (fs::is_regular_file (candidate / "host.html", e)) { found.webRoot = candidate; break; }
        if (folder == folder.parent_path())
            break;
    }
    if (const auto catalogue = module.parent_path() / "Hardware instruments"; fs::is_directory (catalogue, e))
        found.hardwareCatalogue = catalogue;
    return found;
}

/** tools/installer/HostProductTemplate.iss beside the program, or in the checkout of a dev build. */
inline fs::path findProductInstallerScript (const fs::path& programDir)
{
    const auto under = [] (const fs::path& root) { return root / "tools" / "installer" / "HostProductTemplate.iss"; };
    std::vector<fs::path> roots { programDir, programDir.parent_path() };
   #if defined(CONSPIRE_SOURCE_ROOT)
    roots.push_back (cb::pathFromUtf8 (CONSPIRE_SOURCE_ROOT));
   #endif
    std::error_code e;
    for (const auto& root : roots)
        if (fs::is_regular_file (under (root), e))
            return under (root);
    return under (programDir);
}

inline HostageManifest configureForThisProgram (InstrumentHostService::Options& options, bool asPlugin = false)
{
    const auto manifest = readHostageManifest();
    *options.playerTemplate = findPlayerTemplate (manifest, asPlugin);
    options.builtInShowsDirectory = findBuiltInShows();
    options.firstShowFileName = manifest.showFileName;
    // A portable standalone keeps its data beside itself; anything else, and a portable one that
    // cannot write there, in the per-user folder. The keyboard claim stays per computer.
    const auto programDir = hostModuleFolder();
    options.dataDirectory = asPlugin ? productDataDirectory (hostDataRoot(), manifest)
                                     : dataDirectoryFor (manifest, programDir, hostDataRoot());
    options.hardwareClaimDirectory = hostDataRoot();
    options.player = manifest.player;
    labelProductDataDirectory (options.dataDirectory, manifest);

    if (isCreator (manifest, asPlugin))
    {
        options.creator = true;
        options.installerScript = findProductInstallerScript (programDir);
       #if defined(HOSTAGE_CREATOR_PUBLIC_KEY)
        options.creatorPublicKey = HOSTAGE_CREATOR_PUBLIC_KEY;
       #endif
    }
    return manifest;
}

} // namespace conspire::host
