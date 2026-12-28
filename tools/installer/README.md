# Windows Installer Setup

Run the Windows packaging scripts from an x64 Visual Studio environment with
Node, CMake, Ninja and Inno Setup 6. Leave `CONSPIRE_DEV_URL` unset when
testing. CONspire loads its page from disk. INFOrmant has its own installer
and embeds its page in `build\informant\INFOrmant.exe`.

The CONspire staging folder under `build\package\stage` contains

```text
CONspire\
  CONspire.exe
  web\dist\index.html
  web\dist\assets\...
  CE\profiles\test\*.mo-device.json
  CE\sets\...
  CE\panels\...
  tools\node\node.exe
  tools\scripts\...
  templates\ConspireTemplate.vst3\Contents\x86_64-win\ConspireTemplate.vst3
  templates\ConspireTemplate.clap
  templates\ConspireTemplate.lv2\player.dll
  templates\ConspireTemplate.exe
```

## Recommended workflow

From the repo root:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-installer.ps1
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-informant.ps1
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
2. Builds the INFOrmant page and configures the root project with Ninja Multi-Config.
3. Builds the Release native app.
4. Stages the CONspire component with CMake, builds the four players separately
   with Ninja, then stages the tools and bundled Node. Both `-StageOnly` and the full build
   check the program, page, sample profile, exporter, Node and four player binaries.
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

To compile that stage manually from the repository root with Inno Setup on
your PATH, run `ISCC.exe tools\installer\CONspire.iss`. Check that the default
version in the script matches `CE\conspire\CMakeLists.txt` first. The setup
runs bundled prerequisites silently, creates the Start Menu shortcut and
offers a desktop shortcut and launch after installation.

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

## Check the package

Run `pwsh -NoProfile -File tools/installer/test-stage.ps1` to check template copying
and missing or empty files with temporary fixtures on Linux or Windows.

On Windows, run both packaging scripts above with MSVC and Inno Setup 6.
Use a clean x64 VM away from the checkout and without system Node.

1. Install each program separately. Check shortcuts, WebView2 setup and first launch.
2. Open a shipped profile in CONspire, restart and check settings persist.
3. Export a panel as VST3, CLAP, LV2 and standalone. Load the plug-ins in compatible
   hosts, launch the standalone and check MIDI on real hardware.
4. Check INFOrmant opens its embedded page and sees MIDI. Uninstall each program
   and confirm the other still launches.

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
