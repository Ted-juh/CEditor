#pragma once

#include "HostShow.h"
#include "PlayerCreator.h"

// ProductBuilder — Build product in the creator, with nothing but CONspire installed
// (docs/design/hostage-creator-editor-player.md, step 5).
//
// A product is what a player is (PlayerCreator.h) with the editor's manifest and the Host
// Project's identity: the same HoSTage programs copied out and renamed after the product, with
// the show the creator is running. What a player does not have is an installer, and that is the
// one step here that needs anything else installed — Inno Setup 6. Without it the product is
// the folder, which runs where it is, and the build says the installer is what it skipped.
//
//   <destination>/<Product> <version>/
//       Standalone/<Product>[.exe]       HoSTagePluginScanner, HoSTagePluginWorker,
//                                        hostage.json, shows/<Product>.hostageshow
//       VST3/<bundle>.vst3/…             as a player's
//       Read me.txt
//       <Product>-Setup-<version>.exe    when Inno Setup was there
//
// The installer is tools/installer/HostProductTemplate.iss compiled with the switches
// tools/scripts/build-host-product.mjs passes (its isccArgs) — the developer's route to the same
// installer, which a source checkout keeps. CE/web/test/hostProductBuild.test.js holds the two
// lists of switches together, and both to the template's #ifndef defaults.
//
// The base library only (ported: it was the old framework's core module), so a plain test plans
// and builds a product from a fake installation.
//
// ported: as with a player, the programs copied are the ones this HoSTage was built as; building
// those without the old framework is the step 12 exporter's (Codex's), and nothing here waits on
// it. Running ISCC is the service's (range 8), with these arguments.

// ported: the namespace is conspire::product (conspire::host::product before), the one
// HostForward.h declares Request in; HoSTage's own names are used from host.
namespace conspire::product
{
using namespace conspire::host;

/** What a Creator licence is issued for: CONspire as the creator, not any product it builds.
    `HoSTageLicenceTool issue --product 6DA0CC3A-E1E5-465F-9013-91FC7E3CCC27 …` makes one. Fixed
    for good: a changed id is every Creator licence already sold no longer verifying. */
inline constexpr const char* creatorProductId = "6DA0CC3A-E1E5-465F-9013-91FC7E3CCC27";

/** The Host Project's fields that a build reads. */
struct Project
{
    std::string name, version, publisher, appId;
    bool standalone = true;
    bool vst3 = true;

    static Project fromVar (const cv::Value& hostProject)
    {
        Project project;
        project.name       = txt::trim (textOf (prop (hostProject, "productName")));
        project.version    = txt::trim (textOf (prop (hostProject, "version")));
        project.publisher  = txt::trim (textOf (prop (hostProject, "publisher")));
        project.appId      = normaliseProductId (textOf (prop (hostProject, "appId")));
        project.standalone = boolOf (propOr (hostProject, "includeStandalone", true));
        project.vst3       = boolOf (propOr (hostProject, "includeVst3", true));
        return project;
    }
};

struct Request
{
    Project project;
    fs::path show;                  // written by the editor just before: the rig, sounds and all
    fs::path destination;           // the folder the product's folder is made in
    std::vector<fs::path> backingFiles;
};

/** "1.0.0", "2", "10.4.1.7": dotted numbers, which is what an installer's version is. */
inline bool isVersion (const std::string& version)
{
    if (version.empty() || txt::startsWith (version, '.') || txt::endsWith (version, '.') || txt::contains (version, ".."))
        return false;
    return txt::containsOnly (version, "0123456789.");
}

/** The file the product's show ships as: the product's name, as a file name. */
inline std::string showFileName (const Project& project)
{
    const auto name = show::fileNameFor (project.name);
    return ! name.empty() ? name : std::string ("Show") + show::extension();
}

/** The installer's file name before "-Setup-<version>": the product's name with everything but
    letters and digits taken out. "Super Rack!" -> "SuperRack". build-host-product.mjs's
    sanitizeBaseName. */
inline std::string setupBaseName (const Project& project)
{
    std::string base;
    for (auto c : project.name)
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
            base += c;
    return ! base.empty() ? base : std::string ("HostProduct");
}

inline std::string setupFileName (const Project& project)
{
    return setupBaseName (project) + "-Setup-" + project.version + ".exe";
}

/** The editor's manifest: a product is the editor, under its own name and identity, opening its
    show the first time it starts. build-host-product.mjs's hostageManifestJson. */
inline std::string manifestJson (const Project& project)
{
    cv::Object product;
    product.set ("name", project.name);
    product.set ("appId", project.appId);
    cv::Object root;
    root.set ("role", "editor");
    root.set ("product", cv::Value (std::move (product)));
    root.set ("show", showFileName (project));
    return player::readableJson (std::move (root));
}

inline std::string readMe (const Project& project, const std::string& programName,
                           const std::string& bundleName)
{
    StringList lines;
    lines.push_back (project.name + " " + project.version + " - built with HoSTage");
    lines.push_back ("");
    lines.push_back ("This folder is the product as its installer installs it.");
    if (project.standalone)
    {
        lines.push_back ("");
        lines.push_back ("Standalone: " + programName + " and the files beside it. It runs from this folder");
        lines.push_back ("as it is; keep the files together.");
    }
    if (project.vst3)
    {
        lines.push_back ("");
        lines.push_back ("VST3: " + bundleName + ". The installer puts it in the computer's VST3 folder");
        lines.push_back ("(on Windows, C:\\Program Files\\Common Files\\VST3). Every HoSTage product is the same");
        lines.push_back ("plug-in to a DAW, so install one product's VST3 at a time.");
    }
    lines.push_back ("");
    lines.push_back ("The installer is " + setupFileName (project) + ", when Inno Setup 6 was installed on the");
    lines.push_back ("computer that built it. Without it, build again once Inno Setup 6 is installed");
    lines.push_back ("(it is free, from jrsoftware.org), or hand over this folder as it is.");
    lines.push_back ("");
    lines.push_back ("The plug-ins the show uses are not in this folder. Install them on the computer that");
    lines.push_back ("plays, and scan for them in the product's Library utility.");
    return txt::join (lines, "\n") + "\n";
}

/** Everything that would stop the product being built, in words. Without the destination it is
    asked before the folder chooser opens. */
inline StringList problemsWith (const player::Template& from, const Request& request, bool withDestination)
{
    const auto& project = request.project;
    StringList problems;
    if (player::legalName (project.name).empty())
        problems.push_back ("The Host Project needs a product name before it can build.");
    // The installer's script takes these as defines: a quote ends one early, and a brace starts
    // one of Inno Setup's {constants}.
    if (txt::containsAnyOf (project.name, "\"{}"))
        problems.push_back ("A product name cannot contain \" { or }.");
    if (txt::containsAnyOf (project.publisher, "\"{}"))
        problems.push_back ("A publisher cannot contain \" { or }.");
    if (! isVersion (project.version))
        problems.push_back ("The version \"" + project.version + "\" is not dotted numbers, like 1.0.0.");
    if (project.appId.empty())
        problems.push_back ("The Host Project has no installer identity.");
    else if (isReservedProductId (project.appId))
        problems.push_back ("That installer identity is HoSTage's own. A product needs one of its own.");
    if (! project.standalone && ! project.vst3)
        problems.push_back ("The Host Project has no targets enabled — nothing to build.");
    if (project.standalone && ! from.hasStandalone())
        problems.push_back ("There is no HoSTage standalone here to build the product from.");
    if (project.vst3 && ! from.hasVst3())
        problems.push_back ("There is no HoSTage VST3 here to build the product from.");
    // A product finds its instruments with the scanner and plays them in the worker; one without
    // them would install and then do nothing, which is worse than not building.
    const auto helpers = player::helperNames (from);
    if ((project.standalone || project.vst3) && ! txt::contains (helpers, "HoSTagePluginScanner"))
        problems.push_back ("The plug-in scanner (HoSTagePluginScanner) is missing, and every product needs it.");
    if ((project.standalone || project.vst3) && ! txt::contains (helpers, "HoSTagePluginWorker"))
        problems.push_back ("The live plug-in worker (HoSTagePluginWorker) is missing, and every product needs it.");
    if (withDestination && (request.show.empty() || ! fs::is_regular_file (request.show)))
        problems.push_back ("The show to build into the product was not written.");
    if (withDestination && (request.destination.empty() || ! fs::is_directory (request.destination)))
        problems.push_back ("Choose a folder to build the product in.");
    return problems;
}

inline player::Plan plan (const player::Template& from, const Request& request)
{
    player::Plan result;
    result.problems = problemsWith (from, request, true);
    if (! result.problems.empty())
        return result;

    const auto& project = request.project;
    const auto name = player::legalName (project.name);
    // A folder per version, so the build of 1.1 does not land on top of the 1.0 still being sent.
    result.baseFolderName = name + " " + project.version;
    result.folder = player::freshFolder (request.destination, result.baseFolderName);

    player::Contents contents;
    contents.programName = project.standalone ? name + pathText (from.standalone.extension()) : std::string();
    contents.manifest = manifestJson (project);
    contents.standalone = project.standalone;
    contents.vst3 = project.vst3;
    contents.backingFiles = request.backingFiles;
    contents.shows.push_back ({ request.show, showFileName (project) });
    player::addPrograms (result, from, result.folder, contents);

    result.operations.push_back ({ player::Operation::Kind::writeText, {}, result.folder / "Read me.txt",
                                   readMe (project, contents.programName, pathText (from.vst3Bundle.filename())) });
    return result;
}

/** The ISCC command line after the compiler itself: every switch build-host-product.mjs's
    isccArgs passes, in its order, then the script. No shell, so a value with spaces needs no
    quotes. */
inline StringList isccArgs (const player::Template& from, const Request& request,
                            const fs::path& folder, const fs::path& script)
{
    const auto& project = request.project;
    StringList args {
        "/DMyAppName=" + project.name,
        "/DMyAppVersion=" + project.version,
        "/DMyAppPublisher=" + project.publisher,
        "/DMyAppId=" + project.appId,
        "/DMySetupBase=" + setupBaseName (project),
        "/DMySourceDir=" + pathText (folder),
        "/DMyOutputDir=" + pathText (folder),
        std::string ("/DIncludeStandalone=") + (project.standalone ? "1" : "0"),
        std::string ("/DIncludeVst3=") + (project.vst3 ? "1" : "0"),
    };
    if (project.standalone)
        args.push_back ("/DMyAppExeName=" + player::legalName (project.name) + pathText (from.standalone.extension()));
    if (project.vst3)
        args.push_back ("/DMyVst3BundleName=" + pathText (from.vst3Bundle.filename()));
    args.push_back (pathText (script));
    return args;
}

/** Inno Setup 6's compiler where its installer puts it — for everyone, or for this user — or on
    the PATH. Empty where there is none, which off Windows is always. */
inline fs::path findInnoCompiler()
{
   #if defined (_WIN32)
    std::vector<fs::path> candidates;
    for (const auto* variable : { "ProgramFiles(x86)", "ProgramFiles" })
        if (const auto root = cb::pathFromEnvironment (variable); ! root.empty())
            candidates.push_back (root / "Inno Setup 6" / "ISCC.exe");
    if (const auto local = cb::pathFromEnvironment ("LOCALAPPDATA"); ! local.empty())
        candidates.push_back (local / "Programs" / "Inno Setup 6" / "ISCC.exe");
    // ported: PATH split at ';' outside double quotes, the quotes then dropped.
    const auto path = pathText (cb::pathFromEnvironment ("PATH"));
    std::string entry;
    bool quoted = false;
    const auto addEntry = [&candidates] (const std::string& text)
    {
        const auto folder = cb::pathFromUtf8 (txt::trim (txt::replace (text, "\"", "")));
        if (folder.is_absolute())
            candidates.push_back (folder / "ISCC.exe");
    };
    for (const auto c : path)
    {
        if (c == '"') quoted = ! quoted;
        if (c == ';' && ! quoted) { addEntry (entry); entry.clear(); }
        else entry += c;
    }
    addEntry (entry);
    for (const auto& candidate : candidates)
        if (fs::is_regular_file (candidate))
            return candidate;
   #endif
    return {};
}

} // namespace conspire::product
