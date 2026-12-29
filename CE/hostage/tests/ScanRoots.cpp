// Run in a separate process so search path overrides cannot affect other tests.
#include "PluginScannerCoordinator.h"
#include "cb/Files.h"
#include "cb/Uuid.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace conspire::host;

int main()
{
    const auto folder = fs::temp_directory_path() / ("hostage-roots-" + cb::uuid());
    const auto first = folder / "Common Files";
    const auto second = folder / "More";
    fs::create_directories (first / "VST3");
    fs::create_directories (first / "CLAP");
    fs::create_directories (second);

   #if defined (_WIN32)
    fs::create_directories (second / "VST3");
    const bool configured = _wputenv_s (L"COMMONPROGRAMFILES", first.c_str()) == 0
                         && _wputenv_s (L"COMMONPROGRAMFILES(x86)", second.c_str()) == 0;
   #else
    const auto alias = folder / "alias";
    fs::create_directory_symlink (first, alias);
    const auto paths = first.string() + ":" + alias.string() + ":relative:" + second.string();
    const bool configured = setenv ("CLAP_PATH", paths.c_str(), 1) == 0;
   #endif

    const auto roots = PluginScannerCoordinator::defaultVst3Roots();
    const auto contains = [&] (const fs::path& path)
    {
        return std::find (roots.begin(), roots.end(), path) != roots.end();
    };
   #if defined (_WIN32)
    const bool ok = contains (first / "VST3") && contains (first / "CLAP") && contains (second / "VST3");
   #else
    bool ok = contains (first) && contains (second) && ! contains (alias);
    // A system root may be absent or link to an earlier entry. Count physical folders.
   #if defined (__APPLE__)
    for (const auto* path : { "/Network/Library/Audio/Plug-ins/VST3", "/usr/local/lib/lv2", "/usr/lib/lv2" })
   #else
    for (const auto* path : { "/usr/lib64/vst3", "/usr/local/lib64/vst3" })
   #endif
    {
        std::error_code error;
        if (fs::is_directory (path, error))
            ok &= std::count_if (roots.begin(), roots.end(), [&] (const auto& root)
                { return fs::equivalent (root, path, error); }) == 1;
    }
   #endif
    fs::remove_all (folder);
    if (! configured || ! ok)
    {
        std::puts ("Incorrect default plug-in folders");
        for (const auto& root : roots)
            std::puts (cb::utf8FromPath (root).c_str());
        return 1;
    }
    return 0;
}
