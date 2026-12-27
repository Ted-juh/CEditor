# Windows Installer Setup

This project now has a basic Windows packaging flow for Inno Setup 6.

## build/ layout

```text
build/
  native/                 dev build (DEV_MODE=ON, loads UI from the Vite dev server) — what VS opens
  package/                everything the installer pipeline produces:
    build/                the cmake/compiler work tree (DEV_MODE=OFF; wiped each run)
    stage/CONspire/        the assembled install tree — exactly what ships (CONspire.exe, web/dist,
                          tools/node, toolchain scripts, prereq installers)
    installer/            the final CONspire-Setup-<ver>.exe
    private-symbols/      content-addressed worker PDB archives for support; never shipped
```

`native` = the compiled dev build; the `package/` subtree is the release pipeline: **build → stage →
installer**. `package/build` compiles, `cmake --install` copies only the shippable files into
`package/stage/CONspire`, and Inno compresses that into `package/installer`.

## What must be true before an installer works

The installed application cannot rely on the Vite dev server. The native app must be built with:

```powershell
-DCONSPIRE_DEV_MODE=OFF
```

In that mode `CONspire.exe` serves the frontend from files staged next to the executable under:

```text
web\dist\
```

The staged install layout should look like this:

```text
CONspire\
  CONspire.exe
  web\
    dist\
      index.html
      assets\...
```

## Files added for packaging

- `tools/installer/CONspire.iss`
  Inno Setup 6 script.
- `tools/scripts/package-installer.ps1`
  Builds the frontend, builds the native app in installed mode, stages files with `cmake --install`, optionally bundles prerequisites, and compiles the installer.

## Recommended workflow

From the repo root:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-installer.ps1
```

What the script does:

1. Runs `npm run build` in `CE/web`.
2. Configures CMake with `CONSPIRE_DEV_MODE=OFF`.
3. Builds the Release native app.
4. Stages the install tree into `build\package\stage\CONspire` using `cmake --install`.
5. Hashes the live-worker executable and matching PDB into
   `build\package\private-symbols\<version>\<worker-hash>\`; this is outside the install tree.
6. Copies `vc_redist.x64.exe` into the staging folder if Visual Studio provides it locally.
7. Copies `MicrosoftEdgeWebView2RuntimeInstallerX64.exe` into the staging folder if you placed it in `tools\installer\thirdparty\`.
8. Compiles `tools/installer/CONspire.iss` with Inno Setup 6 if `ISCC.exe` is installed.

The symbol archive contains `HoSTagePluginWorker.pdb` and a `symbols.json` manifest with SHA-256
hashes for both the PDB and its exact executable. Keep this directory with release artefacts: it is
what turns an opted-in worker minidump into symbolic stack frames. It is intentionally absent from
`stage/CONspire` and from `CONspire.iss`.

If you only want the staged files and not the final installer executable:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-installer.ps1 -StageOnly
```

## Inno Setup script behavior

`tools/installer/CONspire.iss` installs:

- `CONspire.exe`
- `HoSTagePluginScanner.exe`
- `HoSTagePluginWorker.exe`
- `web\dist\...`
- optional `vc_redist.x64.exe`
- optional `MicrosoftEdgeWebView2RuntimeInstallerX64.exe`

At install time it will:

1. Install the VC++ runtime silently if `vc_redist.x64.exe` is present.
2. Install the WebView2 runtime silently if `MicrosoftEdgeWebView2RuntimeInstallerX64.exe` is present.
3. Create Start Menu and optional desktop shortcuts.
4. Launch CONspire after install unless the user ran the installer silently.

## WebView2 standalone installer

The app uses WebView2 on Windows, so a clean user machine may need the WebView2 Runtime.

Place the Microsoft x64 standalone installer here before packaging:

```text
tools\installer\thirdparty\MicrosoftEdgeWebView2RuntimeInstallerX64.exe
```

Or pass a custom path:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-installer.ps1 `
  -WebView2InstallerPath "C:\path\to\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"
```

## Manual build if you do not want to use the helper script

Build the frontend:

```powershell
cd CE\web
npm run build
cd ..\..
```

Configure and build the native app for installed mode:

```powershell
cmake --preset native -DCONSPIRE_DEV_MODE=OFF
cmake --build --preset native-release
cmake --install build/native --config Release --prefix ".\build\package\stage\CONspire"
```

Compile the Inno installer:

```powershell
"C:\Program Files (x86)\Inno Setup 6\ISCC.exe" `
  "/DMyAppVersion=0.1.0" `
  "/DMySourceDir=C:\dev\Projects\CONspire\build\package\stage\CONspire" `
  "/DMyOutputDir=C:\dev\Projects\CONspire\build\package\installer" `
  "C:\dev\Projects\CONspire\tools\installer\CONspire.iss"
```

## How to test like an end user

Best option:

1. Test on a clean Windows VM.
2. Ensure the VM does not already have your local source tree, build tools, or dev server running.
3. Run the generated installer from `build\package\installer`.
4. Launch from the Start Menu shortcut, not from your repo folder.
5. Confirm the UI loads without `localhost:5173`.
6. Confirm `%APPDATA%\Modus Operandi\CONspire` is created after the first run and settings persist between launches.
7. Uninstall and confirm the program files are removed from `Program Files`.

Good local smoke test:

1. Run `tools/scripts/package-installer.ps1 -StageOnly`.
2. Launch `build\package\stage\CONspire\CONspire.exe`.
3. Verify it opens without the Vite dev server running.

## Current external prerequisites

The built Release executable depends on:

- Microsoft Edge WebView2 Runtime
- Microsoft Visual C++ runtime (`MSVCP140.dll`, `VCRUNTIME140.dll`, `VCRUNTIME140_1.dll`)

That is why the installer supports bundling both prerequisite installers.

## Scripting-language components

The installer offers a **Select Components** page (Inno `[Types]`/`[Components]`):

- **Standard** — Lua, JavaScript, TypeScript (built in; no toolchain).
- **Full** — adds Python, C++, C#, Java scripting.
- **Custom** — pick languages individually.

Each non-builtin component runs `{app}\tools\toolchains\provision.cmd <ids>` (best-effort,
`skipifdoesntexist`) to download its toolchain: Python `python-embed` (~11 MB), C++/C#/Java the
`llvm-mingw`+`ninja` build toolchain, C# `dotnet` (~230 MB), Java `jdk` (~195 MB). These can also be
installed later from the app (**Settings → Scripting Toolchains**) or fetched automatically the first
time you export a panel that uses them. `package-installer.ps1` stages `tools/` (the export + provision
scripts only — toolchain binaries are downloaded on demand, never bundled).

### Bundled Node + per-user toolchain dir

Provisioning and export shell out to Node. The installer **bundles a Node runtime** at
`{app}\tools\node\node.exe` (a single self-contained `node.exe`, staged by `package-installer.ps1` from
the build machine's Node), so a clean machine needs **no** system Node install — both `provision.cmd` and
the app's `findNodeExecutable()` prefer the bundled Node, falling back to a system Node for source
checkouts. If Node is somehow absent, the Scripting Toolchains panel shows a clear "Node not found" note
instead of an empty list.

Install-time provisioning ([Run] steps, elevated) writes toolchains into `{app}\tools\toolchains`. The
installed app runs non-elevated and cannot write under Program Files, so **runtime** Install/Remove (and
on-demand provisioning at first export) writes to a per-user dir instead:
`%LOCALAPPDATA%\Modus Operandi\CONspire\toolchains`. The app sets `CONSPIRE_TOOLCHAIN_DIR` to that path before launching
Node; `resolveToolchain.mjs` checks the per-user dir first, then the bundled `{app}` dir, so toolchains
installed either way resolve. (Removing an install-time-provisioned toolchain under Program Files needs
elevation and is left in place by the in-app Remove.)

### Export: no compiler needed, if the install ships templates

This section used to say a full VST3 export required the C++ build environment, because each
exported VST3 needs a unique **compile-time** identity (FUID). The premise was right about JUCE and
wrong about VST3 — the class id is whatever the module's factory reports — and
`docs/scripting-language-options-and-shippable-export.md` §3a now records both the mistake and the
fix. So:

- An install that ships **prebuilt player templates** in `templates/` exports with **no compiler,
  no CMake and no source tree**: the exporter copies a template and writes the panel inside it
  (`tools/scripts/export-panel-template.mjs`). The plugin derives its identity from that panel at
  load, and the ids are byte-identical to the ones a per-panel relink produced, so sessions saved
  against an older export keep working.
- An install with **neither** templates nor a source tree still cannot export, and says so.
- A **source checkout** keeps the compiling path (`export-panel-vst3.mjs`) and prefers it — it has
  the mileage, and a checkout is a developer machine.

What this changes for packaging: the installer should stage `templates/` alongside `tools/`. One
signed template binary per format serves every panel, which also makes code signing tractable —
sign the template once rather than every export.

The app locates the exporter via `conspireSourceRoot()`, which checks the executable's directory (and its
parent) and the working dir, so the same binary works from a source checkout or an install that staged
`tools/`.
