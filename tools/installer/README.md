# Windows Installer Setup

This project now has a basic Windows packaging flow for Inno Setup 6.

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

`build-conspire.cmd` at the repository root runs this script and asks first whether to run the
checks: **N** (or no answer in 30 seconds) builds as before, **Q** runs the node tests before the
native build and the C++ tests (ctest, in the tree the installer build compiles) after it, and **A**
adds the browser checks (with `--changed`, as CI runs them) and the component checks. A failed check
stops the build before anything is packaged. `build-conspire.cmd none|quick|all` answers without the
question, and `update-and-build.cmd` passes the word on. Called directly, the script takes
`-Checks None|Quick|All` (default `None`); `tools/scripts/Invoke-BuildChecks.ps1` holds the details.

What the script does:

1. Runs `npm ci` in `CE/web` when `package-lock.json` has changed since the last install (or
   `node_modules` is missing), then `npm run build`. `tools/scripts/Sync-WebDependencies.ps1` keeps
   the lockfile's hash in `node_modules\.conspire-lockfile.sha256` to tell.
2. Configures CMake with `CONSPIRE_DEV_MODE=OFF`.
3. Builds the Release native app.
4. Stages the install tree into `build\package\stage\CONspire` using `cmake --install`.
5. Copies `vc_redist.x64.exe` into the staging folder if Visual Studio provides it locally.
6. Copies `MicrosoftEdgeWebView2RuntimeInstallerX64.exe` into the staging folder if you placed it in `tools\installer\thirdparty\`.
7. Compiles `tools/installer/CONspire.iss` with Inno Setup 6 if `ISCC.exe` is installed.

CONspire carries no plug-in scanner or worker, and no copy of HoSTage to build products from: HoSTage
left CONspire (Modus Operandi, step 6) and is packaged on its own (`tools/scripts/package-hostage.ps1`).
That packaging archives the worker's private symbols (`HoSTagePluginWorker.pdb` and a `symbols.json`
manifest with SHA-256 hashes for the PDB and its exact executable) under `private-symbols\` beside the
HoSTage package, outside what is installed. Keep it with release artefacts so opted-in worker
minidumps can be symbolicated.

If you only want the staged files and not the final installer executable:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-installer.ps1 -StageOnly
```

## Inno Setup script behavior

`tools/installer/CONspire.iss` installs:

- `CONspire.exe`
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

### Off Windows

The PowerShell script, `vcvars64.bat` and Inno Setup are Windows-only, but the staging step they
depend on is not. With the app built off Windows as `CLAUDE.md` describes, `cmake --install` stages
the same tree the installer packs, and the staged app run from outside the repository proves it
serves its UI from its own `web/dist`:

```bash
cmake --install build/app --component CONspire --prefix /tmp/stage
cd /tmp/stage && ./CONspire        # under Xvfb, as in CLAUDE.md
```

Checked in October 2026: the tree had `CE/profiles`, `CE/sets`, the control-set starters, the app,
the scanner and `web/dist`, and the app opened its editor from `/tmp`. Since December 2026 the
scanner and worker are HoSTage's alone (Modus Operandi, step 6), and the CONspire component installs
neither.

## Current external prerequisites

The built Release executable depends on:

- Microsoft Edge WebView2 Runtime
- Microsoft Visual C++ runtime (`MSVCP140.dll`, `VCRUNTIME140.dll`, `VCRUNTIME140_1.dll`)

That is why the installer supports bundling both prerequisite installers.
