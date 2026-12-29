#pragma once

#include "HostageManifest.h"
#include "FileNames.h"

#include <cv/Json.h>

#include <cstdlib>
#include <filesystem>
#include <utility>

// PlayerCreator — making a player out of the HoSTage that is running
// (docs/design/hostage-creator-editor-player.md, step 4).
//
// A player is the same programs as the HoSTage that makes it, with a manifest that says "player"
// and a few shows beside them. So making one is copying: this program's standalone and its two
// helpers, its VST3 bundle, a hostage.json with the player's own identity, the shows, and a
// note on what to do with the folder. No compiler, no Node.js, no installer: the result is a
// folder, which is also what a USB stick wants.
//
//   <destination>/<Player name>/
//       Standalone/<Player name>[.exe]   HoSTagePluginScanner, HoSTagePluginWorker
//                  hostage.json          shows/*.hostageshow
//       VST3/<bundle>.vst3/…             helpers beside the module; hostage.json and shows/
//                                        in Contents/Resources
//       Read me.txt
//
// The plan is a list of operations worked out before anything is touched, so everything that
// would stop it is said at once and nothing is half-made; carrying it out undoes itself on the
// first failure. The base library only (ported: it was the old framework's core module), so a
// plain test proves it.
//
// ported: the programs copied are the ones this HoSTage was built as. Until the step 12 exporter
// (Codex's) builds HoSTage's standalone and VST3 without the old framework, those are whatever
// the build at hand made; nothing here builds anything, so nothing here waits on it.

// ported: the namespace is conspire::player (conspire::host::player before), the one
// HostForward.h declares Template and Request in; HoSTage's own names are used from host.
namespace conspire::player
{
using namespace conspire::host;

/** What a player is made of: the HoSTage that is running, found by its shell. */
struct Template
{
    fs::path standalone;                    // the standalone program
    std::vector<fs::path> companions;       // the plug-in scanner and the live worker
    fs::path vst3Bundle;                    // a whole .vst3 folder
    fs::path webRoot;                       // the page HoSTage runs (a web/dist holding host.html)
    fs::path hardwareCatalogue;             // "Hardware instruments", when there is one beside it

    bool hasPage() const       { return ! webRoot.empty() && fs::is_regular_file (webRoot / "host.html"); }

    bool hasStandalone() const { return ! standalone.empty() && fs::is_regular_file (standalone); }
    bool hasVst3() const       { return ! vst3Bundle.empty() && fs::is_directory (vst3Bundle)
                                     && txt::equalsIgnoreCase (pathText (vst3Bundle.extension()), ".vst3"); }
};

struct Request
{
    std::string name;
    std::string appId;                      // the player's own identity, minted by the caller
    std::vector<fs::path> shows;            // the first is the one it opens on its first start
    bool standalone = true;
    bool vst3 = true;
    bool portable = false;                  // the standalone keeps its data beside it (step 6)
    fs::path destination;                   // the folder the player's folder is made in
    std::vector<fs::path> backingFiles;
};

struct Operation
{
    enum class Kind { copyFile, copyProgram, copyFolder, writeText, remove };
    Kind kind;
    fs::path from, to;
    std::string text;
};

struct Plan
{
    fs::path folder;                        // <destination>/<name>, or a numbered one beside it
    std::string baseFolderName;
    std::vector<Operation> operations;
    StringList problems;                    // why it cannot be made, in words; empty when it can
    StringList notes;                       // what the player will lack, in words
};

/** The player's name as a file name: what a file system refuses taken out, and no leading dots. */
inline std::string legalName (const std::string& name)
{
    const auto legal = txt::trim (legalFileName (txt::trim (name)));
    return txt::trim (legal.substr (std::min (legal.find_first_not_of ('.'), legal.size())));
}

/** ported: JSON as the old framework wrote it for a person to read, an indented object. */
inline std::string readableJson (cv::Object object)
{
    cv::WriteOptions pretty;
    pretty.pretty = true;
    return cv::write (cv::Value (std::move (object)), pretty);
}

inline std::string manifestJson (const Request& request)
{
    cv::Object product;
    product.set ("name", txt::trim (request.name));
    product.set ("appId", request.appId);
    cv::Object root;
    root.set ("role", "player");
    root.set ("product", cv::Value (std::move (product)));
    if (! request.shows.empty())
        root.set ("show", pathText (request.shows.front().filename()));
    if (request.portable)
        root.set ("portable", true);
    return readableJson (std::move (root));
}

inline std::string readMe (const Request& request, const std::string& programName,
                           const std::string& bundleName, bool standalone, bool vst3)
{
    StringList lines;
    lines.push_back (txt::trim (request.name) + " - a HoSTage player");
    lines.push_back ("");
    lines.push_back ("It plays the shows it came with, and any show you import into it. It does not make");
    lines.push_back ("screens or control pages; that is done in the HoSTage editor.");
    if (standalone)
    {
        lines.push_back ("");
        lines.push_back ("On its own: the Standalone folder can go anywhere, a USB stick included. Start");
        lines.push_back (programName + " in it. Keep the files beside it together.");
        if (request.portable)
        {
            lines.push_back ("It keeps its rig, shows and settings in a Data folder beside it, so they go");
            lines.push_back ("wherever the folder goes. On a computer it has not been on, scan for plug-ins");
            lines.push_back ("once in its Library utility. Where it cannot write beside itself, it keeps them");
            lines.push_back ("on that computer instead.");
        }
    }
    if (vst3)
    {
        lines.push_back ("");
        lines.push_back ("In a DAW: copy " + bundleName + " from the VST3 folder into your VST3 folder");
        lines.push_back ("(on Windows, C:\\Program Files\\Common Files\\VST3) and rescan in the DAW.");
        lines.push_back ("Every HoSTage player is the same plug-in to a DAW, so install one player's VST3 at a time.");
    }
    lines.push_back ("");
    lines.push_back ("The plug-ins the shows use are not in this folder. Install them on the computer that");
    lines.push_back ("plays, and scan for them in the player's Library utility.");
    return txt::join (lines, "\n") + "\n";
}

/** The folders directly inside `folder` (ported: the old framework's child-file search). With an
    extension, only those whose name ends in it, as "*.vst3" did. */
inline std::vector<fs::path> childFolders (const fs::path& folder, const std::string& extension = {})
{
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
        if (it->is_directory (error)
            && (extension.empty() || txt::equalsIgnoreCase (pathText (it->path().extension()), extension)))
            found.push_back (it->path());
    std::sort (found.begin(), found.end());
    return found;
}

inline bool hasFiles (const fs::path& folder)
{
    std::error_code error;
    for (fs::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
        if (it->is_regular_file (error))
            return true;
    return false;
}

/** Where a bundle keeps its binary: the folder under Contents named for the platform. */
inline fs::path bundleBinaryFolder (const fs::path& bundle)
{
    for (const auto& child : childFolders (bundle / "Contents"))
        if (pathText (child.filename()) != "Resources" && hasFiles (child))
            return child;
    return {};
}

/** Everything that would stop a player being made, in words. Without the destination it can be
    asked before the folder chooser opens, so nobody picks a folder for a player that cannot be. */
inline StringList problemsWith (const Template& from, const Request& request, bool withDestination)
{
    StringList problems;
    if (legalName (request.name).empty())
        problems.push_back ("Give the player a name.");
    if (normaliseProductId (request.appId).empty())
        problems.push_back ("The player has no identity of its own.");
    if (request.shows.empty())
        problems.push_back ("Choose at least one show for the player.");
    for (const auto& show : request.shows)
        if (! fs::is_regular_file (show))
            problems.push_back ("The show \"" + pathText (show.stem()) + "\" is not there any more.");
    if (! request.standalone && ! request.vst3)
        problems.push_back ("Choose the standalone, the VST3, or both.");
    if (request.standalone && ! from.hasStandalone())
        problems.push_back ("This HoSTage has no standalone program to copy.");
    if (request.vst3 && ! from.hasVst3())
        problems.push_back ("This HoSTage has no VST3 to copy.");
    if (! from.hasPage())
        problems.push_back ("This HoSTage has no page to copy (web/dist with host.html).");
    if (withDestination && (request.destination.empty() || ! fs::is_directory (request.destination)))
        problems.push_back ("Choose a folder to put the player in.");
    return problems;
}

/** What goes into a copy of the programs: the standalone's new name, the manifest, and the shows
    with the names they go in under. Players and products (ProductBuilder.h) differ only here. */
struct Contents
{
    std::string programName;                                // the standalone's file name in the copy
    std::string manifest;                                   // hostage.json
    std::vector<std::pair<fs::path, std::string>> shows;    // a show, and the file name it goes in as
    bool standalone = true;
    bool vst3 = true;
    std::vector<fs::path> backingFiles;
};

/** The operations that put the programs into `folder`: Standalone/ and VST3/, each with its
    helpers, its hostage.json and its shows. */
inline void addPrograms (Plan& result, const Template& from, const fs::path& folder, const Contents& contents)
{
    const auto addShows = [&result, &contents] (const fs::path& into)
    {
        for (const auto& [show, name] : contents.shows)
            result.operations.push_back ({ Operation::Kind::copyFile, show, into / cb::pathFromUtf8 (name), {} });
        for (const auto& file : contents.backingFiles)
            result.operations.push_back ({ Operation::Kind::copyFile, file,
                                           into / "Backing files" / file.filename(), {} });
    };
    const auto addCompanions = [&result, &from] (const fs::path& into)
    {
        for (const auto& helper : from.companions)
            if (fs::is_regular_file (helper))
                result.operations.push_back ({ Operation::Kind::copyProgram, helper, into / helper.filename(), {} });
    };

    if (contents.standalone)
    {
        const auto standalone = folder / "Standalone";
        result.operations.push_back ({ Operation::Kind::copyProgram, from.standalone, standalone / cb::pathFromUtf8 (contents.programName), {} });
        auto linkLicenses = from.standalone.parent_path() / "Link-Licenses.txt";
        if (! fs::is_regular_file (linkLicenses))
            linkLicenses = from.standalone.parent_path().parent_path() / "Resources" / "Link-Licenses.txt";
        if (fs::is_regular_file (linkLicenses))
            result.operations.push_back ({ Operation::Kind::copyFile, linkLicenses, standalone / linkLicenses.filename(), {} });
        addCompanions (standalone);
        // The page and the hardware catalogue: the copy looks for both beside itself, as HoSTage does.
        if (from.hasPage())
            result.operations.push_back ({ Operation::Kind::copyFolder, from.webRoot, standalone / "web" / "dist", {} });
        if (! from.hardwareCatalogue.empty() && fs::is_directory (from.hardwareCatalogue))
            result.operations.push_back ({ Operation::Kind::copyFolder, from.hardwareCatalogue,
                                           standalone / from.hardwareCatalogue.filename(), {} });
        result.operations.push_back ({ Operation::Kind::writeText, {}, standalone / "hostage.json", contents.manifest });
        addShows (standalone / "shows");
    }

    if (contents.vst3)
    {
        const auto bundle = folder / "VST3" / from.vst3Bundle.filename();
        const auto resources = bundle / "Contents" / "Resources";
        result.operations.push_back ({ Operation::Kind::copyFolder, from.vst3Bundle, bundle, {} });
        // What the HoSTage being copied shipped with is its own, not the copy's: its manifest
        // is replaced, and its shows and factory rack go (a factory rack would open before the
        // copy's show on the first start).
        result.operations.push_back ({ Operation::Kind::remove, {}, resources / "shows", {} });
        result.operations.push_back ({ Operation::Kind::remove, {}, resources / "factory-performance.json", {} });
        if (const auto binaries = bundleBinaryFolder (from.vst3Bundle); ! binaries.empty())
            addCompanions (bundle / "Contents" / binaries.filename());
        // The plug-in looks for its page from its own folder upwards; Contents/web/dist is the first
        // place it finds inside the bundle. A bundle that already carries one keeps it.
        if (from.hasPage() && ! fs::is_regular_file (from.vst3Bundle / "Contents" / "web" / "dist" / "host.html"))
            result.operations.push_back ({ Operation::Kind::copyFolder, from.webRoot, bundle / "Contents" / "web" / "dist", {} });
        result.operations.push_back ({ Operation::Kind::writeText, {}, resources / "hostage.json", contents.manifest });
        addShows (resources / "shows");
    }
}

/** A folder named `name` in `destination`, never over another one: a second of the same name is
    numbered. */
inline fs::path freshFolder (const fs::path& destination, const std::string& name)
{
    auto folder = destination / cb::pathFromUtf8 (name);
    for (int n = 2; fs::exists (folder); ++n)
        folder = destination / cb::pathFromUtf8 (name + " " + std::to_string (n));
    return folder;
}

/** The helpers the template has, by name without the extension. */
inline StringList helperNames (const Template& from)
{
    StringList names;
    for (const auto& helper : from.companions)
        if (fs::is_regular_file (helper))
            names.push_back (pathText (helper.stem()));
    return names;
}

inline Plan plan (const Template& from, const Request& request)
{
    Plan result;
    const auto name = legalName (request.name);
    result.problems = problemsWith (from, request, true);
    if (! result.problems.empty())
        return result;

    result.baseFolderName = name;
    result.folder = freshFolder (request.destination, name);

    Contents contents;
    contents.programName = request.standalone ? name + pathText (from.standalone.extension()) : std::string();
    contents.manifest = manifestJson (request);
    contents.standalone = request.standalone;
    contents.vst3 = request.vst3;
    contents.backingFiles = request.backingFiles;
    for (const auto& show : request.shows)
        contents.shows.push_back ({ show, pathText (show.filename()) });
    addPrograms (result, from, result.folder, contents);

    result.operations.push_back ({ Operation::Kind::writeText, {}, result.folder / "Read me.txt",
                                   readMe (request, contents.programName, pathText (from.vst3Bundle.filename()),
                                           request.standalone, request.vst3) });

    // What it will lack, said before it is made.
    const auto helpers = helperNames (from);
    if (! txt::contains (helpers, "HoSTagePluginScanner"))
        result.notes.push_back ("The plug-in scanner was not found, so the player will not be able to scan for plug-ins.");
    if (! txt::contains (helpers, "HoSTagePluginWorker"))
        result.notes.push_back ("The live plug-in worker was not found, so the player will not load plug-ins.");
    return result;
}

/** Carries a plan out. On the first failure everything made so far is removed again. */
inline cb::Result execute (const Plan& plan, fs::path* actualFolder = nullptr)
{
    if (! plan.problems.empty())
        return cb::Result::fail (txt::join (plan.problems, " "));

    auto folder = plan.folder;
    for (int suffix = 2;; ++suffix)
    {
        std::error_code ec;
        if (fs::create_directory (folder, ec))
            break;
        if ((ec && ec != std::errc::file_exists) || ! actualFolder)
            return cb::Result::fail ("Could not reserve export folder " + pathText (folder));
        folder = plan.folder.parent_path() / cb::pathFromUtf8 (plan.baseFolderName + " " + std::to_string (suffix));
    }
    if (actualFolder) *actualFolder = folder;

    const auto fail = [&folder] (const std::string& what)
    {
        std::error_code ignored;
        fs::remove_all (folder, ignored);
        return cb::Result::fail (what);
    };

    // Rebase lexically. A regular file can now occupy the proposed folder name.
    for (const auto& op : plan.operations)
    {
        const auto relative = op.to.lexically_normal().lexically_relative (plan.folder.lexically_normal());
        if (relative.empty() || relative == "." || pathText (*relative.begin()) == "..")
            return fail ("Export target is outside the planned folder.");
        const auto target = folder / relative;
        std::error_code ec;
        if (op.kind != Operation::Kind::remove)
        {
            fs::create_directories (target.parent_path(), ec);
            if (! fs::is_directory (target.parent_path()))
                return fail ("Could not make the folder " + pathText (target.parent_path()) + ".");
        }

        switch (op.kind)
        {
            case Operation::Kind::copyFile:
            case Operation::Kind::copyProgram:
                if (! fs::copy_file (op.from, target, fs::copy_options::overwrite_existing, ec) || ec)
                    return fail ("Could not copy " + pathText (op.from.filename()) + " to " + pathText (target) + ".");
                // A copy is a new file; on Linux and macOS a program has to be told it may run.
                if (op.kind == Operation::Kind::copyProgram)
                    fs::permissions (target, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                                     fs::perm_options::add, ec);
                break;
            case Operation::Kind::copyFolder:
                fs::copy (op.from, target, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
                if (ec)
                    return fail ("Could not copy " + pathText (op.from.filename()) + " to " + pathText (target) + ".");
                break;
            case Operation::Kind::writeText:
                if (! writeTextAtomically (target, op.text))
                    return fail ("Could not write " + pathText (target) + ".");
                break;
            case Operation::Kind::remove:
                fs::remove_all (target, ec);
                if (ec)
                    return fail ("Could not remove " + pathText (target) + ".");
                break;
        }
    }
    return cb::Result::ok();
}

// -- finding the template ----------------------------------------------------------------------

/** The VST3 that belongs with a standalone: in a build tree, the bundle CMake made beside it;
    installed, the bundle in the system's VST3 folder whose manifest names the same product. An
    unbranded program finds none installed rather than guess at another product's bundle. */
inline fs::path findSiblingVst3 (const fs::path& standalone, const std::string& appId)
{
    const auto programDir = standalone.parent_path();
    const std::vector<fs::path> buildTree {
        programDir.parent_path().parent_path() / "CEHostVST3_artefacts" / programDir.filename() / "VST3",
        programDir.parent_path().parent_path() / "CEHostVST3_artefacts" / "VST3",
    };
    for (const auto& folder : buildTree)
        for (const auto& bundle : childFolders (folder, ".vst3"))
            return bundle;

    if (appId.empty())
        return {};

    std::vector<fs::path> installed;
   #if defined (_WIN32)
    const auto common = cb::pathFromEnvironment ("CommonProgramFiles");
    installed.push_back ((common.empty() ? fs::path (L"C:\\Program Files\\Common Files") : common) / "VST3");
    const auto localAppData = cb::pathFromEnvironment ("LOCALAPPDATA");
    if (! localAppData.empty())
        installed.push_back (localAppData / "Programs" / "Common" / "VST3");
   #elif defined (__APPLE__)
    installed.push_back ("/Library/Audio/Plug-Ins/VST3");
    installed.push_back (cb::pathFromEnvironment ("HOME") / "Library/Audio/Plug-Ins/VST3");
   #else
    installed.push_back (cb::pathFromEnvironment ("HOME") / ".vst3");
    installed.push_back ("/usr/lib/vst3");
    installed.push_back ("/usr/local/lib/vst3");
   #endif
    for (const auto& folder : installed)
        for (const auto& bundle : childFolders (folder, ".vst3"))
            if (readHostageManifestBeside (bundleBinaryFolder (bundle)).appId == appId)
                return bundle;
    return {};
}

} // namespace conspire::player
