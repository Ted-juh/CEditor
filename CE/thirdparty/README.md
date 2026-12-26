# Vendored third-party SDKs

## clap-juce-extensions

The CLAP wrapper for the player plugin, vendored so the build works offline. The root
`CMakeLists.txt` pulls it in with `add_subdirectory(CE/thirdparty/clap-juce-extensions ...)` when
`CEDITOR_CLAP` is ON, which is inside the `CEDITOR_BUILD_APP` guard — it attaches itself to the
`CEditorPlayerVST` target, so there is nothing for it to attach to off Windows.

Version, upstream and the pinned commits are in
[`clap-juce-extensions/VENDORED.md`](clap-juce-extensions/VENDORED.md), which is also where the
update procedure lives. It used to sit in a `ThirdParty/` folder of its own at the repo root;
vendored code has one home now, and this is it.

## WebView2

**`webview2/` is what the build uses.** `CMakeLists.txt` points `WEBVIEW2_DIR` at
`CE/thirdparty/webview2/build/native` and links `WebView2LoaderStatic.lib` out of it. Nothing reads
the `.nupkg`.

**`webview2.nupkg` is kept anyway, and this file is the reason.** It is the exact NuGet package the
directory beside it was extracted from, and without it there is no record of WHICH SDK the app is
compiled against — the extracted tree carries headers and libs but not a version anybody can read at
a glance. Eight megabytes to be able to answer "which WebView2?" without guessing is a trade worth
making, and it was nearly deleted as a duplicate for exactly that reason.

| | |
| --- | --- |
| Package | `Microsoft.Web.WebView2` |
| Version | **1.0.2535.41** |
| Source | https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.2535.41 |
| SHA-256 | `c9c5518e4d7efa9079ad87bafb64f3c8e8edca0e95d34df878034b880a7af56b` |

To upgrade: download the new `.nupkg`, replace this one, delete `webview2/` and unzip the package
into it (a `.nupkg` is a zip), then update the version and hash above. The layout the build wants is
`webview2/build/native/…` — that is the package's own layout, so a plain extraction is correct.

### Not to be confused with the runtime installer

The SDK here compiles the app. It is **not** what the installer ships to an end user — that is the
WebView2 **Runtime** redistributable, `MicrosoftEdgeWebView2RuntimeInstallerX64.exe`, which
`tools/scripts/package-installer.ps1` looks for under `tools/installer/thirdparty/` and warns about
if it is missing. That file is deliberately not committed: `.gitignore` excludes `*.exe`, and it is
a prerequisite you place on the build machine. Two different artifacts, two different directories,
and mixing them up is easy enough that it is written down here.

## choc

Header-only C++ helpers from Tracktion, ISC licence. Two uses: the player plug-in's script-MIDI
output queue, and INFOrmant's window and web view, which take the place of JUCE's there. Which
headers, which commits, and the local patches to the FIFO are in
[`choc/VENDORED.md`](choc/VENDORED.md).

## libremidi

MIDI ports on every system's own MIDI API, BSD 2-clause and MIT. INFOrmant's MIDI input, in place of
JUCE's. The release, what was left out and the build options INFOrmant sets are in
[`libremidi/VENDORED.md`](libremidi/VENDORED.md).
