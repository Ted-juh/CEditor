#pragma once
#include "TrustedWebBrowser.h"

#include <cstring>
#include <optional>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginInstantiator.h"
#include "PluginCatalog.h"
#include "PngResourceValidation.h"
#include "HostageManifest.h"
#include "InstrumentHostService.h"
#include "EmbeddedWebBundle.h" // PlayerWebData — the embedded web bundle (host.html rides in it)
#include "../WebViewProfileFolders.h"

// HostRuntimeShared — the glue both generated Hostage targets share.
//
// The standalone (HostRuntimeShell) and the outer VST3's editor (HostPluginProcessor) each
// stand up the same three pieces: a WebView serving host.html out of the embedded bundle, one
// "instrumentHost" bridge listener feeding an InstrumentHostService, and an isolated VST3
// instantiator backed by the live plug-in worker. Duplicating that glue is how the two targets
// would drift apart — the editor's preview already went through every mistake this file now
// prevents (the callAsync marshal, the description-XML parse, the worker discovery), so both
// wrappers read it from here.
//
// Header-only and app-target-only on purpose: everything in it needs PlayerWebData or
// WebView2, which exist only under CEDITOR_BUILD_APP. The service itself stays testable
// without any of this — these helpers are exactly the part a test replaces with stubs.

namespace ceditor::host
{

// -- serving host.html from the embedded bundle -----------------------------------------------
// Mirror of PlayerHost's providePlayerResource with the entry swapped: Vite emits unique asset
// basenames, so a basename lookup over PlayerWebData is unambiguous and host-path-independent —
// it paints inside any DAW regardless of where the module was loaded from.

inline juce::String hostRuntimeMimeFor (const juce::File& file)
{
    auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".html") return "text/html; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") return "application/javascript; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".json" || ext == ".map") return "application/json; charset=utf-8";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".woff2") return "font/woff2";
    if (ext == ".woff") return "font/woff";
    if (ext == ".ttf") return "font/ttf";
    if (ext == ".wasm") return "application/wasm";
    return "application/octet-stream";
}

inline juce::File hostRuntimeDistFolder()
{
    // Installed layout: web/dist next to the executable (or module).
    auto installed = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                         .getParentDirectory().getChildFile ("web").getChildFile ("dist");
    if (installed.getChildFile ("host.html").existsAsFile())
        return installed;

    // Build tree: walk up looking for CE/web/dist (or web/dist); the depth differs between
    // the standalone and the plugin bundle, so don't assume a fixed number of parents.
    auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (int i = 0; i < 8 && dir.getFullPathName().isNotEmpty(); ++i)
    {
        for (auto candidate : { dir.getChildFile ("CE").getChildFile ("web").getChildFile ("dist"),
                                dir.getChildFile ("web").getChildFile ("dist") })
            if (candidate.getChildFile ("host.html").existsAsFile())
                return candidate;

        auto parent = dir.getParentDirectory();
        if (parent == dir) break;
        dir = parent;
    }
    return installed;
}

inline std::optional<juce::WebBrowserComponent::Resource>
provideHostRuntimeResource (const juce::String& rawPath)
{
    auto path = rawPath.upToFirstOccurrenceOf ("?", false, false)
                       .upToFirstOccurrenceOf ("#", false, false);
    if (path.isEmpty() || path == "/") path = "/host.html";
    if (path.contains ("..")) return std::nullopt;

    // Plug-in pictures, the same token route the editor serves (WebViewHost.cpp): the registry
    // maps token -> file, and only a PNG that passes the resource check is served, as PNG. The
    // generated product had no such route, so its tiles always showed initials.
    if (path.startsWith ("/plugin-snapshot/"))
    {
        const auto token = path.fromFirstOccurrenceOf ("/plugin-snapshot/", false, false);
        const auto file = PluginSnapshotRegistry::instance().resolve (token);
        juce::MemoryBlock png;
        if (token.isEmpty() || ! file.existsAsFile() || ! file.hasFileExtension ("png")
            || ! file.loadFileAsData (png) || ! ceditor::isSafePngResource (png.getData(), png.getSize()))
            return std::nullopt;
        std::vector<std::byte> bytes (png.getSize());
        if (! bytes.empty()) std::memcpy (bytes.data(), png.getData(), png.getSize());
        return juce::WebBrowserComponent::Resource { std::move (bytes), "image/png" };
    }
    auto basename = path.fromLastOccurrenceOf ("/", false, false);
    if (basename.isEmpty()) basename = "host.html";
    const auto mimeName = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (basename);

    auto makeResource = [] (const void* data, size_t size, juce::String mime)
    {
        std::vector<std::byte> bytes (size);
        if (size > 0) std::memcpy (bytes.data(), data, size);
        return juce::WebBrowserComponent::Resource { std::move (bytes), std::move (mime) };
    };

    if (auto bytes = ceditor::embeddedWebFile (basename))
        return juce::WebBrowserComponent::Resource { std::move (*bytes), hostRuntimeMimeFor (mimeName) };

    // Fallback: filesystem dist (dev / build tree) if the bundle wasn't embedded.
    auto file = hostRuntimeDistFolder().getChildFile (basename);
    if (file.existsAsFile())
    {
        juce::MemoryBlock blk;
        if (file.loadFileAsData (blk))
            return makeResource (blk.getData(), blk.getSize(), hostRuntimeMimeFor (file));
    }
    return std::nullopt;
}

// -- the WebView, slimmed to one listener ------------------------------------------------------
// The runtime page speaks the same protocol the editor's preview does: one "instrumentHost"
// event in, the instrumentHost* events out. `onCommand` receives the payload already marshalled
// to the message thread; the caller guards its own lifetime (SafePointer or an owned service).

inline juce::WebBrowserComponent::Options
makeHostWebViewOptions (const juce::String& userDataFolderName,
                        std::function<void (const juce::var& payload)> onCommand)
{
    // As the player's: this process's and this binary's, shared by its webviews (one per webview with
    // CEDITOR_WEBVIEW2_SHARED=0); the folders gone processes left are swept (WebViewProfileFolders.h).
    const auto userDataFolder = ceditor::webview::profileFolderForNewWebView (userDataFolderName);

    auto webview2Options = juce::WebBrowserComponent::Options::WinWebView2()
        .withBackgroundColour (juce::Colour (0xFF1E1E1E))
        .withStatusBarDisabled()
        .withUserDataFolder (userDataFolder);

    // WebView2 by name on Windows only, as WebViewHost.cpp and PlayerHost.cpp do: elsewhere JUCE
    // accepts the platform default alone, and naming webview2 there means the missing-runtime
    // message instead of HoSTage (WebKitGTK on Linux; the bridge is window.__JUCE__ on every
    // backend).
    auto options = juce::WebBrowserComponent::Options()
       #if JUCE_WINDOWS
        .withBackend (juce::WebBrowserComponent::Options::Backend::webview2)
       #endif
        .withKeepPageLoadedWhenBrowserIsHidden()
        .withWinWebView2Options (webview2Options)
        .withNativeIntegrationEnabled()
        .withEventListener ("instrumentHost", [handler = std::move (onCommand)] (const juce::var& payload)
        {
            juce::MessageManager::callAsync ([handler, payload] { handler (payload); });
        });

   #if defined(CEDITOR_DEV_MODE) && CEDITOR_DEV_MODE
    return options.withResourceProvider ([] (const auto& p) { return provideHostRuntimeResource (p); },
                                         juce::String ("http://localhost:5173"));
   #else
    return options.withResourceProvider ([] (const auto& p) { return provideHostRuntimeResource (p); });
   #endif
}

inline juce::String hostRuntimeStartUrl()
{
   #if defined(CEDITOR_DEV_MODE) && CEDITOR_DEV_MODE
    return "http://localhost:5173/host.html";
   #else
    return juce::WebBrowserComponent::getResourceProviderRoot();
   #endif
}

// -- finding the factory rack ------------------------------------------------------------------
// The Host Project's authored Performance ships as factory-performance.json: beside the
// standalone's exe, and in the VST3 bundle's Contents/Resources (the SDK's own place for
// things that are not the binary — the same convention the panel sidecar uses). Missing is
// fine: a product built without a saved rack starts empty.

inline juce::File findFactoryPerformance()
{
    const auto moduleDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                               .getParentDirectory();

    for (const auto& candidate : { moduleDir.getChildFile ("factory-performance.json"),
                                   moduleDir.getParentDirectory().getChildFile ("Resources")
                                            .getChildFile ("factory-performance.json") })
        if (candidate.existsAsFile())
            return candidate;

    return {};
}

// -- which program this is ---------------------------------------------------------------------
// hostage.json (HostageManifest.h) says whether this copy of HoSTage is the editor or a player,
// and which product it is. Its product decides the data folder; the claim on the keyboard stays
// in the folder every HoSTage shares, because one keyboard has one owner whichever product holds
// it; and a product that now has a folder of its own is offered the rig it kept in the shared one.

inline HostageManifest readHostageManifest()
{
    return readHostageManifestBeside (juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                          .getParentDirectory());
}

/** The shows that ship with the program: a shows folder beside the standalone's exe, or in the
    VST3 bundle's Contents/Resources — where the factory rack has always been looked for. */
inline juce::File findBuiltInShows()
{
    const auto moduleDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                               .getParentDirectory();
    for (const auto& candidate : { moduleDir.getChildFile ("shows"),
                                   moduleDir.getParentDirectory().getChildFile ("Resources")
                                            .getChildFile ("shows") })
        if (candidate.isDirectory())
            return candidate;
    return {};
}

/** What a player made here is copied from (PlayerCreator.h): this program. The standalone
    offers itself, its helpers and the VST3 that belongs with it; the VST3 can only offer its own
    bundle, since it cannot know where a standalone was installed. */
inline player::Template findPlayerTemplate (const HostageManifest& manifest, bool asPlugin);

/** tools/installer/HostProductTemplate.iss, the script Build product's installer is made with:
    beside the program as HoSTage's installer puts it, or in the checkout of a dev build. A file
    that is not there means "build the folder only", which ProductBuilder.h already says aloud. */
inline juce::File findProductInstallerScript (const juce::File& programDir)
{
    const auto under = [] (const juce::File& root)
    {
        return root.getChildFile ("tools").getChildFile ("installer").getChildFile ("HostProductTemplate.iss");
    };
    juce::Array<juce::File> roots { programDir, programDir.getParentDirectory() };
   #if defined (CEDITOR_SOURCE_ROOT)
    roots.add (juce::File (CEDITOR_SOURCE_ROOT));
   #endif
    for (const auto& root : roots)
        if (under (root).existsAsFile())
            return under (root);
    return under (programDir);
}

inline HostageManifest configureForThisProgram (InstrumentHostService::Options& options,
                                                bool asPlugin = false)
{
    const auto manifest = readHostageManifest();
    options.playerTemplate = findPlayerTemplate (manifest, asPlugin);
    options.builtInShowsDirectory = findBuiltInShows();
    options.firstShowFileName = manifest.showFileName;
    // A portable standalone keeps its data beside itself; anything else, and a portable one that
    // cannot write there, in the per-user folder. The keyboard claim stays per computer either
    // way: it is about the CTRL49 on this desk, not about the stick.
    const auto programDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                .getParentDirectory();
    options.dataDirectory = asPlugin ? productDataDirectory (hostDataRoot(), manifest)
                                     : dataDirectoryFor (manifest, programDir, hostDataRoot());
    options.hardwareClaimDirectory = hostDataRoot();
    // Only a product that may have used the shared folder is offered what is in it: every
    // product built before each had a folder of its own was an editor. A player was made after,
    // and the shared rig was never its own; nor was a portable program's.
    if (manifest.hasProduct() && ! manifest.player
        && options.dataDirectory == productDataDirectory (hostDataRoot(), manifest))
        options.legacyDataDirectory = hostDataRoot();
    options.player = manifest.player;
    labelProductDataDirectory (options.dataDirectory, manifest);

    // Build product (ProductBuilder.h) was the editor's Hostage tab until HoSTage left the editor
    // (Modus Operandi step 6); the HoSTage standalone is the creator now: the one Michael ships,
    // packaged as a product with HoSTage's own id, or a dev build with no manifest at all. A
    // product built with it is the same program with an id of its own, and is not one; nor is a
    // player, nor the VST3, which cannot know where an installer could run.
    const bool isHostageItself = ! manifest.hasProduct()
                              || manifest.appId == normaliseProductId (hostageOwnAppId);
    if (! asPlugin && isHostageItself && ! manifest.player)
    {
        options.creator = true;
        options.installerScript = findProductInstallerScript (programDir);
       #if defined (CEDITOR_CREATOR_PUBLIC_KEY)
        // Set at configure time (CEDITOR_CREATOR_PUBLIC_KEY_FILE); without it Build product
        // asks for no Creator licence.
        options.creatorPublicKey = CEDITOR_CREATOR_PUBLIC_KEY;
       #endif
    }
    return manifest;
}

// -- finding the scanner worker ----------------------------------------------------------------
// The generated product ships CEditorPluginScanner beside its binaries, same as the editor
// does; a dev build finds it in the build tree. A path that resolves to nothing is fine to
// hand over — the coordinator pre-checks existence and reports "scanner worker not found"
// instead of blaming a module.

inline juce::File findHostWorkerNamed (const juce::String& workerName,
                                       const juce::Array<juce::File>& extraDirectories = {})
{
    // For the standalone this is the exe's directory; for a plug-in JUCE resolves it to the
    // loaded module, so "beside the binary" covers both installs.
    const auto moduleDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                               .getParentDirectory();

    juce::Array<juce::File> candidates;
    candidates.add (moduleDir.getChildFile (workerName));
    for (const auto& dir : extraDirectories)
        candidates.add (dir.getChildFile (workerName));

    // Build tree: the helper lands in build/native/<Config>/ while target artefacts nest in
    // <Target>_artefacts/<Config>/ (plug-ins one level deeper again), so walk up a few levels
    // looking for a sibling of the same config name.
    auto dir = moduleDir;
    for (int i = 0; i < 4; ++i)
    {
        auto parent = dir.getParentDirectory();
        if (parent == dir) break;
        candidates.add (parent.getChildFile (moduleDir.getFileName()).getChildFile (workerName));
        dir = parent;
    }

    for (const auto& candidate : candidates)
        if (candidate.existsAsFile())
            return candidate;

    return candidates.getFirst();
}

inline juce::File findHostScannerWorker (const juce::Array<juce::File>& extraDirectories = {})
{
   #if JUCE_WINDOWS
    return findHostWorkerNamed ("CEditorPluginScanner.exe", extraDirectories);
   #else
    return findHostWorkerNamed ("CEditorPluginScanner", extraDirectories);
   #endif
}

inline juce::File findHostLiveWorker (const juce::Array<juce::File>& extraDirectories = {})
{
   #if JUCE_WINDOWS
    return findHostWorkerNamed ("CEditorPluginWorker.exe", extraDirectories);
   #else
    return findHostWorkerNamed ("CEditorPluginWorker", extraDirectories);
   #endif
}

inline player::Template findPlayerTemplate (const HostageManifest& manifest, bool asPlugin)
{
    player::Template found;
    const auto module = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    if (asPlugin)
    {
        // <bundle>.vst3/Contents/<platform>/<module>
        const auto bundle = module.getParentDirectory().getParentDirectory().getParentDirectory();
        if (bundle.hasFileExtension (".vst3") && bundle.isDirectory())
            found.vst3Bundle = bundle;
    }
    else
    {
        found.standalone = module;
        found.vst3Bundle = player::findSiblingVst3 (module, manifest.appId);
    }
    for (const auto& helper : { findHostScannerWorker(), findHostLiveWorker() })
        if (helper.existsAsFile())
            found.companions.add (helper);
    return found;
}

} // namespace ceditor::host
