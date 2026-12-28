# Vendored third-party SDKs

## quickjs

QuickJS-ng, the JavaScript engine that runs panel scripts, MIT licence, used by its C API from
`CE/core/scripting/src/JsScriptEngine.cpp`. The release, why this one, the files kept and the one local patch are in
[`quickjs/VENDORED.md`](quickjs/VENDORED.md).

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
