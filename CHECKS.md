# What Michael runs at home, per pull request

Linux checks run here don't cover MSVC, `#if JUCE_WINDOWS` code, Windows installers or real DAWs.
This is what each open pull request still needs on your PC. Agents keep it current; a row goes when
its pull request is merged.

| PR | Step | On your PC (Developer shell for C++) | Why it can't be done here |
| --- | --- | --- | --- |
| #91 | 2, web modules | `cd CE/web && npm run test:all`; open the editor, the monitor and HoSTage once | Nothing Windows-only; a quick look at the three pages |
| #92 | 3, INFOrmant | Build `CE/informant` with MSVC (`cmake -S CE/informant -B build/informant`), run its ctest; open INFOrmant, tick a port, play a key; tick a port another program holds, close that program, click **Look again** | WinMM, WebView2 and a port held by another program exist only on Windows |
| #94 | 4, Panel Probe | Build and run CTest with MSVC using `CE/plugin-probe/README.md`. Follow its DAW checklist in CLAP and VST3. Check 150% scaling, close and reopen mid-drag, and recall a preset while stopped. In VST3 also deactivate and reactivate during a drag. | WebView2 parenting, DPI and real DAW gestures |
| #95 | 6, HoSTage out | `ctest` (all, Release); `cd CE/web && npm run test:all`; `tools/scripts/package-installer.ps1` and `tools/scripts/package-hostage.ps1` both finish; install HoSTage and check **Project → Build product** is there; check CEditor has no Hostage menu item; **Release checks** before a release (packaging changed) | MSVC, both Windows installers, Inno Setup |
| #96 | 5, copy converter | After the rename, use the command in #96 with a small folder of your own test files and a new destination. Check the report, open the copies, and verify linked profiles and images. Keep originals. | Windows paths and the renamed app |
| #97 | Current JSON behaviour | Build `MoValueCorpusTests` in Release and run `ctest --test-dir build/native -C Release -R "^MoValueCorpus$" -V`. Compare the counts with #97. | Check whether MSVC and Windows produce the same numeric results as Linux. |
| #101 | 9.1, Designer | Check capture isolation in both split positions and in the separate tab as described below. | Windows UI and MIDI input. |
| #104 | Home checks | In Windows PowerShell 5.1 run `.\tools\scripts\home-checks.ps1 -WhatIf`, then in x64 VS Developer PowerShell run `.\tools\scripts\home-checks.ps1` and compare the printed summary with the dated file. | Linux verification used PowerShell 7 and stand-in commands. |
| #106 | Step 5.4 module tabs | From New open Forger (components), Interrogator (device profiles) and Diversion (animations) with a panel open. At 150% scaling check the tab prefix and document name, the overflow menu, the library’s **Open in Forger (components)**, the bindings’ **Interrogator (device profiles)** and the picker’s **Open in Interrogator (device profiles)** for clipping or awkward wrapping. | Windows WebView2 scaling |
| #107 | Step 5 panel and profile loading | Run `node tools/scripts/open-all.mjs`. Expect zero failures. Build `cmake --build build/native --config Release --target CEditorDeviceProfileTests` and run `ctest --test-dir build/native -C Release -R '^DeviceProfileEngine$' --output-on-failure` for the full GAIA SH-01 vectors. | Windows MSVC |
| #109 | Profile warnings | Build `CEditorDeviceProfileTests` in Release. Run `ctest --test-dir build/native -C Release -R '^DeviceProfileEngine Generated help | **Merge last, before the rename.** Wait for Codex to update from main and verify the merged manuals. Run the full web tests and rebuild the web bundle. In the installed app, open Help → Documentation and move a section to the separate window. Check it opens at the same heading. | Windows WebView2 |

When a row is done, tell either agent "#NN checked" (or what failed) and we update it.

## #101 — Interrogator web separation

Run from `CE/web` with the web dependencies installed. These checks cover step 9.1.
The editor supplies undo history, the current tab, open panels and capture storage.
The isolated Designer page supplies history and runs without a panel document.

### Node

```sh
node --import ./test/support/register-svelte.mjs --test --test-concurrency=3 \
  test/dpd*.test.js test/capture*.test.js test/manual*.test.js test/dump*.test.js \
  test/moduleImports.test.js test/deviceProfileSettingsUndo.test.js \
  test/reviewCloseOutWiring.test.js test/unsavedWork.test.js test/profileImpact.test.js
```

The import check starts at the Designer and every module in its screen directory, including
unused helpers. It reports the import chain if any path reaches the panel or control store.
The undo tests cover tab and split focus, separate profiles, edits, saves and closing a profile.

### Chromium

Set `CHROMIUM_PATH` if the browser is outside Playwright's usual locations.
Build just the Designer page with the existing browser configuration.

```sh
node --input-type=module -e "
  import { build } from 'vite';
  import config from './browser-checks/vite.config.mjs';
  const options = config.build.rollupOptions;
  options.input = options.input.filter(page => page.endsWith('/profileDesigner.html'));
  await build({ ...config, configFile: false });
"
node browser-checks/profileDesigner.mjs
node browser-checks/tutorial.mjs
```

The first check opens converted and hand-made profiles, edits parameters, imports manuals
and exercises simulated MIDI capture and undo. The tutorial opens the Designer from the
editor, creates a profile from a manual, checks its parameters and message shapes, then
visits Capture and Save. No hardware is needed.

### Panel capture isolation

1. Open a panel with a local draft assigned to its synth and open the Designer beside it.
2. Select Capture, send a controller change from the mapped input, start a session and
   start capturing. Sweep CC 80, name it Drive and keep it. Empty sessions are discarded.
   Check that the panel's saved capture session names that draft.
3. Open the same draft in its own Designer tab. Capture should offer a new session because
   the tab has no active panel.
4. Return to the original panel and select Capture in the split view. Check for the
   “Resumed from this panel” notice and the learned Drive control.
 --output-on-failure`. In the editor check Yamaha reface DX and TWISTfm open without mapping warnings. | Windows MSVC and WebView2 |
| #108 | Generated help | **Merge last, before the rename.** Wait for Codex to update from main and verify the merged manuals. Run the full web tests and rebuild the web bundle. In the installed app, open Help → Documentation and move a section to the separate window. Check it opens at the same heading. | Windows WebView2 |

When a row is done, tell either agent "#NN checked" (or what failed) and we update it.

## #101 — Interrogator web separation

Run from `CE/web` with the web dependencies installed. These checks cover step 9.1.
The editor supplies undo history, the current tab, open panels and capture storage.
The isolated Designer page supplies history and runs without a panel document.

### Node

```sh
node --import ./test/support/register-svelte.mjs --test --test-concurrency=3 \
  test/dpd*.test.js test/capture*.test.js test/manual*.test.js test/dump*.test.js \
  test/moduleImports.test.js test/deviceProfileSettingsUndo.test.js \
  test/reviewCloseOutWiring.test.js test/unsavedWork.test.js test/profileImpact.test.js
```

The import check starts at the Designer and every module in its screen directory, including
unused helpers. It reports the import chain if any path reaches the panel or control store.
The undo tests cover tab and split focus, separate profiles, edits, saves and closing a profile.

### Chromium

Set `CHROMIUM_PATH` if the browser is outside Playwright's usual locations.
Build just the Designer page with the existing browser configuration.

```sh
node --input-type=module -e "
  import { build } from 'vite';
  import config from './browser-checks/vite.config.mjs';
  const options = config.build.rollupOptions;
  options.input = options.input.filter(page => page.endsWith('/profileDesigner.html'));
  await build({ ...config, configFile: false });
"
node browser-checks/profileDesigner.mjs
node browser-checks/tutorial.mjs
```

The first check opens converted and hand-made profiles, edits parameters, imports manuals
and exercises simulated MIDI capture and undo. The tutorial opens the Designer from the
editor, creates a profile from a manual, checks its parameters and message shapes, then
visits Capture and Save. No hardware is needed.

### Panel capture isolation

1. Open a panel with a local draft assigned to its synth and open the Designer beside it.
2. Select Capture, send a controller change from the mapped input, start a session and
   start capturing. Sweep CC 80, name it Drive and keep it. Empty sessions are discarded.
   Check that the panel's saved capture session names that draft.
3. Open the same draft in its own Designer tab. Capture should offer a new session because
   the tab has no active panel.
4. Return to the original panel and select Capture in the split view. Check for the
   “Resumed from this panel” notice and the learned Drive control.
