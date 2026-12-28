# Vendored third-party SDKs

## choc

Header-only C++ helpers from Tracktion, ISC licence: JSON and values where they are still used, QuickJS for the
scripting runtime, and the player's script-MIDI output queue. The programs' windows and web views are no
longer choc's but our own, `CE/core/window` (plan step 17), and a test (`suiteHasNoChocGui`) keeps choc's
window, web view and message loop out of them. Which headers, which commits, and the local patches to the
FIFO are in [`choc/VENDORED.md`](choc/VENDORED.md).

## libremidi

MIDI ports on every system's own MIDI API, BSD 2-clause and MIT. The MIDI ports of every program, through
CE/core/midi. The release, what was left out and the build options INFOrmant sets are in
[`libremidi/VENDORED.md`](libremidi/VENDORED.md).

## lv2

The C headers of the LV2 plug-in specification, ISC licence. HoSTage's plug-in worker hosts LV2 plug-ins on
them; the Turtle reader and the hosting are our own code, and no LV2 library (lilv, serd, suil...) is built.
The release and commit are in [`lv2/VENDORED.md`](lv2/VENDORED.md).

## webview2

Microsoft's WebView2 SDK, version 1.0.2535.41 (`Microsoft.Web.WebView2.nuspec`), BSD-style licence
(`LICENSE.txt`). The platform SDK of the Windows web view in `CE/core/window`: the two headers
(`build/native/include/`) and the loader for x64, x86 and arm64. MSVC builds link the static loader
(`WebView2LoaderStatic.lib`); other compilers (MinGW) build `WebView2Loader.dll`'s bytes into the program,
which writes them out once under `%LOCALAPPDATA%\CONspire\WebView2\Loader` and loads them, so a program or
plug-in stays one file. Nothing else of the package is kept.
