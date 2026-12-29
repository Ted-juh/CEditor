# CONspire

**CONspire** (originally *Ctrlr Editor*) builds editors for hardware synthesisers — and the editors
it builds are instruments in their own right.

Point it at a device, lay out a panel, and every knob is bound to a real synth parameter with the
range and option names the manual gives it. That much other editors do. What no other editor does
is the rest of the panel: it can **play** the synth. Chord pads, an arpeggiator, a ribbon keyboard,
drum pads, a harmoniser and a phrase sequencer emit notes. Four independent modulation
sources — geometric, gestural, generative and physical — move parameters on hardware that has none
of its own. A transport that follows MIDI clock or the DAW playhead, a setlist, a keyboard splitter
and a panic button make it a stage rig. Preset Constellation and Timbre Space turn a patch library
into a map you navigate by musical intention rather than by parameter number.

Panels carry behaviour written in any of seven languages, and export as a VST3, CLAP, LV2 or
standalone application, so the hardware ends up in a DAW session behaving like a plugin.

Windows only for now, and unsigned — see [RELEASE-NOTES.md](RELEASE-NOTES.md) before installing.
[docs/README.md](docs/README.md) is the full documentation index.

## Architecture

- **Svelte** — all UI (editor + runtime components)
- **Our own C++** — the programs (`CE/conspire`, `CE/hostage`, ...) and shared libraries
  (`CE/core`), on our own window and web view, native MIDI, QuickJS-ng (JavaScript) and the
  CLAP/VST3/LV2 headers
- **A web view** — WebView2 on Windows, WebKitGTK on Linux, bridging the Svelte UI to the C++
- **Vite** — development server with hot reload
- **Panel scripting** — Lua, JavaScript, TypeScript, Python, C++, C# and Java, each stored
  and run in the language it was written in. One shared API across all of them; see the
  [scripting manual](docs/scripting-manual.md) and the [docs index](docs/README.md).

The editor UI runs entirely in Svelte. The C++ handles the non-visual backend: MIDI, files and
device profiles. The page reaches it through `window.__conspire__` (`CE/conspire/src/Bridge.cpp`).

## Project Structure

```
CE/conspire/                 CONspire, the editor (Main.cpp, Bridge.cpp, Session.cpp, ...)
CE/hostage/                  HoSTage, the host, with its plug-in scanner and worker
CE/informant/                INFOrmant          CE/interrogator/   Interrogator
CE/forger/                   Forger             CE/plugin-probe/   the exported plug-in and player
CE/core/                     Shared libraries: value, base, midi, osc, deviceprofile, scripting, ...

CE/web/src/                  Svelte frontend
  CE_Application/            Editor application (layout, panels, menus, tools, scripting)
  CE_Panel/                  Panel-side renderers
  Player.svelte, player.js   The exported panel's own entry point
```

Forger (components) lives in `CE_Application/sections/` (the `Custom*` editors),
not in a folder of its own.

## Getting Started

### Prerequisites

- **Git** — [git-scm.com](https://git-scm.com/)
- **Node.js** (v20+) — [nodejs.org](https://nodejs.org/)
- **CMake** (3.25+) — [cmake.org](https://cmake.org/)
- **Visual Studio 2022+** (Windows) with the "Desktop development with C++" workload
- **Linux:** `libgtk-3-dev libwebkit2gtk-4.1-dev libasound2-dev`

### Clone and Setup

```bash
# 1. Clone the repository
git clone --branch conspire https://github.com/Ted-juh/CEditor.git CONspire
cd CONspire

# 2. Install the Svelte/Vite frontend dependencies
cd CE/web
npm install
cd ../..
```

### Build standalone HoSTage for Windows x64

Run `build-hostage.cmd` from the repository root to update the current branch,
run the HoSTage web and packaging tests, rebuild the standalone app and both
helpers, and create `build/package/installer/HoSTage-Setup-<version>.exe`.
The version comes from `tools/installer/hostage-windows.json`. The build log
is `build/build-hostage.log`. The script uses Inno Setup 6, the Visual Studio
x64 redistributable and the WebView2 offline installer in `tools/installer/thirdparty`.

From PowerShell at the repository root, run:

```powershell
.\tools\scripts\build-native.ps1 -HoSTageOnly
```

This builds the production web UI, then the Release standalone and its two plug-in
helpers with MSVC and Ninja. The program is in
`build/hostage-windows/CEHostStandalone_artefacts/Release/HoSTage.exe`.
Keep `HoSTagePluginScanner.exe` and `HoSTagePluginWorker.exe` beside it.

To stage the official Windows installer inputs after that build, run from the repository root:

```powershell
node tools/scripts/build-host-product.mjs --stage-only --project tools/installer/hostage-windows.json --build-dir build/hostage-windows --out build/hostage-windows-package
```

The assembler writes the standalone program, its two helpers and an editor-role
`hostage.json` under `build/hostage-windows-package/stage/Standalone`. Private
crash symbols go in a sibling directory. Keep the product manifest's `appId`
stable across releases so upgrades and per-user product data keep the same identity.
The Windows preset reads the product name, publisher and version from this same
manifest when compiling the executable.

To compile the installer, install Inno Setup 6 and place the Microsoft x64
VC++ redistributable from your build toolchain (`vc_redist.x64.exe`) and the
Evergreen offline installer (`MicrosoftEdgeWebView2RuntimeInstallerX64.exe`)
in `build/hostage-windows-package/prerequisites`. Then run:

```powershell
node tools/scripts/build-host-product.mjs --project tools/installer/hostage-windows.json --build-dir build/hostage-windows --out build/hostage-windows-package --prerequisites-dir build/hostage-windows-package/prerequisites
```

The setup executable is written to `build/hostage-windows-package/installer`.

### Running in Development

You need two things running side by side: the Vite dev server (serves the Svelte UI with hot reload) and CONspire (the native window with the web view).

**Terminal 1 — Start the Svelte dev server:**
```bash
cd CE/web
npm run dev
```
This starts Vite on `http://localhost:5173`. Keep this running.

**Terminal 2 — Build and run the C++ backend:**
```bash
# Recommended (handles VS developer environment + deterministic config)
powershell -ExecutionPolicy Bypass -File ./tools/scripts/build-native.ps1 -Configuration Debug

# Alternative preset-based flow (needs `npm run build:informant` in CE/web first)
cmake --preset native
cmake --build --preset native-debug

# Run, showing the dev server's page
set CONSPIRE_DEV_URL=http://localhost:5173
./build/native/CE/conspire/Debug/CONspire.exe
```

CONspire opens a window that loads the Svelte UI from the Vite dev server. You can also open `http://localhost:5173` directly in your browser for UI-only development (runs with mock data, no C++ backend).

### Development Workflow

| What you're editing | What to do |
|---|---|
| Svelte UI (`CE/web/src/`) | Just save the file — Vite hot reloads instantly |
| CSS / styling | Same — instant hot reload |
| C++ (`CE/conspire/`, `CE/core/`, ...) | Rebuild with `powershell -ExecutionPolicy Bypass -File ./tools/scripts/build-native.ps1 -Configuration Debug`, then restart the app |
| CMakeLists.txt | Re-run `cmake --preset native`, then rebuild |
| package.json (new npm dependency) | Run `cd CE/web && npm install`, then restart Vite |

### Project Folder Overview

```
CONspire/
  CE/
    thirdparty/              Vendored libraries (QuickJS-ng, WebView2, CLAP, VST3, LV2, sqlite, ...)
    conspire/ hostage/ ...   The programs and CE/core, the shared libraries (see the tree above)
    dpd/                     Device profile schema, codecs and profile tooling
    web/                     Svelte frontend
      src/
        CE_Application/      Editor app (layout, menus, panels, tools, scripting, bridge)
        CE_Panel/            Panel-side renderers
      test/                  Node test suite (npm test)
      package.json           Node dependencies
      vite.config.js         Vite configuration
  docs/                      User-facing docs — start at docs/README.md
    design/                  Design records for the editor and its tooling
  CMakeLists.txt             Builds every program and runs their tests
  build/                     Build output (gitignored)
  tools/
    installer/               Inno Setup script and installer assets
    scripts/                 Build, packaging, export and doc-generation helpers
      build-native.ps1       Windows-native build helper (loads vcvars + builds preset)
      gen-api-explorer.mjs   Builds docs/api-explorer.html from the scripting contract
```

### Troubleshooting

- **Vite not found / npm errors** — Make sure Node.js is installed and `npm install` was run in the `CE/web/` directory.
- **INFOrmant page is not built** — Run `npm run build:informant` in `CE/web` before configuring.
- **`windows.h` missing during native build** — Build from a VS developer environment or use `tools/scripts/build-native.ps1` (it initializes `vcvars64.bat` automatically).
- **Debug/Release confusion** — Use presets: `native-debug` and `native-release` build to `build/native`, so configuration is explicit.
- **App shows blank white window** — Make sure the Vite dev server is running on port 5173 before launching the app.
- **Port 5173 in use** — Another Vite instance may be running. Kill it or check `CE/web/vite.config.js` for the port setting.

## Contributing

1. Fork the repository
2. Create a feature branch (`git checkout -b feature/my-feature`)
3. Follow the folder structure conventions — UI code in `CE_Application/`, runtime components in `CE_Panel/`, etc.
   Property-panel hints and tooltips follow [docs/property-hints.md](docs/property-hints.md).
4. Test in both the browser (`localhost:5173`) and the app
5. Submit a pull request

## License

CONspire and its programs are **proprietary** (see [LICENSE](LICENSE)): the terms for the programs
are in [docs/legal/EULA.md](docs/legal/EULA.md), and for plug-ins exported with CONspire in
[docs/legal/EXPORT-TERMS.md](docs/legal/EXPORT-TERMS.md). Both are drafts until a lawyer has read
them. The repository was AGPLv3 while it linked JUCE ([docs/license-decision.md](docs/license-decision.md));
it no longer does, and the owner chose a closed licence on 2026-12-29.
