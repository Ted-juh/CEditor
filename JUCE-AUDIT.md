# Everything in the repository that uses or depends on JUCE

Read from the code on 2026-12-27 (conspire plus step 10.1, `claude/mo-step-10-shell`). Every tracked file
outside the vendored `JUCE/` folder was searched for "juce" and "JUCE": **583 files**. The counts below are
lines that mention JUCE, not lines of code. The goal: none of this is left, and the `JUCE/` folder itself
(60 MB: headers, libraries, and the helper programs `juceaide`, `juce_vst3_helper`, `juce_lv2_helper`) is
deleted at the end.

Re-run the count with: `git ls-files | grep -v ^JUCE/ | xargs grep -c -i juce` (files over 0).

## By plan step

| Step | What | JUCE lines | Files |
|---|---|---|---|
| 7 | Our own value type, instead of `juce::var` / `DynamicObject` / `JSON` everywhere | done in `CE/core/value` (#160) | — |
| 8 | INFOrmant's engine: the device profiles (`CE/src/DeviceProfile`) | 1,564 | 19 |
| 10 | **CONspire's own program**: window, web view, bridge, settings, files (`CE/src` root files below) | ~950 | 22 |
| 10 | Scripting: JUCE's JavaScript engine, Lua and Python bindings (`CE/src/Scripting`) | 1,259 | 13 |
| 10 | ControlSurface (CTRL49 and other surfaces) | 779 | 29 |
| 10 | OSC (`CE/src/Osc`) | 160 | 4 |
| 10 | Update check (`UpdateCheck.h`, JUCE's URL fetch) | 17 | 1 |
| 12 | Exported panels: player plug-in and standalone (`CE/src/Player`) | 1,080 | 16 |
| 12 | Export identity (`CE/src/Export`) | 94 | 5 |
| 12 | `clap-juce-extensions` (vendored; the CLAP wrapper around a JUCE plug-in) | 591 | 18 |
| 12 | Export scripts: `export-panel-template.mjs` (juce_lv2_helper, juce_vst3_helper, JUCE's plug-in IDs), `export-panel-vst3.mjs`, `package-installer.ps1` (ships the helpers) | 24 | 3 |
| 12 | Native handlers (C++, Java, C#): `NativeHandlerEngine` and its test scripts build against vendored JUCE (`tools/scripts/nativeHandlers/*`) | 65 | 5 |
| 12 | Toolchain notes: the bundled clang "builds the JUCE plugin" (`tools/toolchains/*`) | 12 | 4 |
| 13 | HoSTage's own program: rack, mixer, audio devices, Performance (`CE/src/InstrumentHost`, `CE/src/Performance`) | 8,120 + 1,335 | 139 |
| 13 | HoSTage's licence: the paid code that unlocks more than the free edition's plug-ins is checked with JUCE's RSA (`juce_cryptography`) in `CE/src/Licensing`, and made by `CE/tools/LicenceToolMain.cpp`. Targets `HoSTageLicensingTests`, `HoSTageLicenceTool`. Our own RSA check replaces it: same editions, same codes, no change to the terms | 105 + 33 | 7 |
| 14 | HoSTage's plug-in worker and scanner (inside `CE/src/InstrumentHost`) | in the 8,120 | — |
| 7-14 | C++ tests, one per area above (`CE/tests`) | 4,552 | 51 |

## CONspire's own program (step 10), file by file

`ValueTreeBridgeHandlers.cpp` (401), `ValueTreeBridge.cpp` (85), `ScriptFiles.h` (83), `WebViewHost.cpp` (75),
`ValueTreeBridge.h` (42), `WebViewProfileFolders.cpp` (36), `AppSettings.h` (36), `ValueTreeBridgeState.cpp`
(29), `DocumentationWindow.h` (19), `UpdateCheck.h` (17), `SharedPropertiesFile.h` (16),
`WebViewProfileFolders.h` (14), `NativeFileAccess.h` (14), `ScriptFileDialog.h` (12), `SharedJsonFile.h` (10),
`MainWindow.h` (8), `WebViewHost.h` (7), `TrustedWebBrowser.h` (7), `EmbeddedWebBundle.h` (7),
`AtomicFileWrite.h` (7), `Main.cpp` (6), `QuitGate.h` (2). The new program in `CE/conspire` replaces all of
them; they are deleted when it takes over.

## Build (`CMakeLists.txt`, 336 lines)

- `juce_add_gui_app`: CONspire, CONspirePlayer, CEHostStandalone (HoSTage).
- `juce_add_plugin`: CONspirePlayerVST (VST3, Standalone, LV2, AU; CLAP through clap-juce-extensions),
  CEHostVST3 (HoSTage as a plug-in), PackageSmokeInstrument (a test instrument for the installer).
- `juce_add_binary_data`: CONspireData, PlayerWebData (the page, embedded).
- About 70 test programs that link `juce_core` and other JUCE modules.
- `JUCEConfig.cmake` through `JUCE/lib`, and the helper programs through `JUCE/bin`
  (`CEDITOR_JUCE_HELPER_DIR`, the Wine wrappers in CLAUDE.md).

## The web app

- `CE/web/src/juce-framework-frontend.d.ts`: types for JUCE's page bridge. Goes with the old programs.
- `window.__JUCE__`: the fallback in `shared/hostBridge.js` (only one place left, after #163), and the
  `__JUCE__` global in `eslint.config.js`.
- `scrub/JuceScrub.svelte` and `scrub/README.md`: named after JUCE's slider drag; check what it copies.
- `stores/deviceProfileLocalEngine.js`: reads numbers "the way `(double) juce::var` reads them", so it
  matches the C++ engine. When step 8 lands it matches `cv::Value` instead.
- `ctrlrImport/*`: reads Ctrlr's panel files, which are written in JUCE's own formats (its ValueTree
  binary, base64 and `String::getIntValue`). That is reading a file format, not JUCE code, and stays as long
  as Ctrlr import stays. The comments are reworded so they describe the format.
- `CE/web/test` (52 files) and `CE/web/browser-checks` (36 files): mostly the `__JUCE__` page bridge in
  test fixtures; they move to `__conspire__`.

## Tools, docs and the rest

- `tools/verification/probe-synth`: a JUCE test synth (`ProbeSynth.cpp`). Replace with a CLAP one.
- `tools/rtsan`: the real-time-safety check runs the player's script MIDI through JUCE.
- `.github/workflows/*`: build steps that configure JUCE (they start only by hand).
- `CE/thirdparty/choc/choc/gui/choc_WebView.h`: mentions JUCE only in comments; nothing to do.
- `CE/thirdparty/clap-wrapper/cmake/wrap_auv2.cmake`: a comment; nothing to do.
- `CLAUDE.md`, `docs/wine-compile.md`, `docs/license-decision.md`, `docs/plugin-validation.md` and
  67 docs in all: rewritten when the code they describe goes.
- `CE/core/*/cmake/CheckNoJuce.cmake`: the check that keeps JUCE out. Stays.

## Not JUCE, but noted

`JUCE/VENDORED.md` lists local patches to JUCE (the Linux web-view bridge, the LV2 helper). They die with
the folder.
