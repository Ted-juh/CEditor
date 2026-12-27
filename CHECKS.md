# What Michael runs at home, per pull request

Linux checks run here don't cover MSVC, `#if JUCE_WINDOWS` code, Windows installers or real DAWs.
This is what each open pull request still needs on your PC. Agents keep it current; a row goes when
its pull request is merged.

| PR | Step | On your PC (Developer shell for C++) | Why it can't be done here |
| --- | --- | --- | --- |
| #91 | 2, web modules | `cd CE/web && npm run test:all`; open the editor, the monitor and HoSTage once | Nothing Windows-only; a quick look at the three pages |
| #113 | NRPN feedback | On a synth with NRPN transmit enabled, turn a mapped knob and check the matching control and value in the editor and exported Player. Check coarse and fine moves, then switch input and check the previous selection is forgotten. On Peak, Summit or LXR-02, verify ordinary CC38 still moves the right control after a 7-bit NRPN. |
| #111 | INFOrmant profile storage into #92 | Build Release with MSVC and run both ctests. With the naming page in WebView2, assign a profile to two inputs, restart with one unplugged, reconnect and check MIDI names. Clear each in turn and check the copy disappears only after the last choice. Check a missing copy gives a warning and leaves the input selected. |
| #92 | 3, INFOrmant | Build `CE/informant` with MSVC (`cmake -S CE/informant -B build/informant`), run its ctest; open INFOrmant, tick a port, play a key; tick a port another program holds, close that program, click **Look again** | WinMM, WebView2 and a port held by another program exist only on Windows |
| #94 | 4, Panel Probe | Build and run CTest with MSVC using `CE/plugin-probe/README.md`. Follow its DAW checklist in CLAP and VST3. Check 150% scaling, close and reopen mid-drag, and recall a preset while stopped. In VST3 also deactivate and reactivate during a drag. | WebView2 parenting, DPI and real DAW gestures |
| #95 | 6, HoSTage out | `ctest` (all, Release); `cd CE/web && npm run test:all`; `tools/scripts/package-installer.ps1` and `tools/scripts/package-hostage.ps1` both finish; install HoSTage and check **Project → Build product** is there; check CEditor has no Hostage menu item; **Release checks** before a release (packaging changed) | MSVC, both Windows installers, Inno Setup |
| #96 | 5, copy converter | After the rename, use the command in #96 with a small folder of your own test files and a new destination. Check the report, open the copies, and verify linked profiles and images. Keep originals. | Windows paths and the renamed app |
| #97 | Current JSON behaviour | Build `MoValueCorpusTests` in Release and run `ctest --test-dir build/native -C Release -R "^MoValueCorpus$" -V`. Compare the counts with #97. | Check whether MSVC and Windows produce the same numeric results as Linux. |
| #101 | 9.1, Designer | Check capture isolation in both split positions and in the separate tab as described below. | Windows UI and MIDI input. |
| #104 | Home checks | In Windows PowerShell 5.1 run `.\tools\scripts\home-checks.ps1 -WhatIf`, then in x64 VS Developer PowerShell run `.\tools\scripts\home-checks.ps1` and compare the printed summary with the dated file. | Linux verification used PowerShell 7 and stand-in commands. |
| #106 | Step 5.4 module tabs | From New open Forger (components), Interrogator (device profiles) and Diversion (animations) with a panel open. At 150% scaling check the tab prefix and document name, the overflow menu, the library’s **Open in Forger (components)**, the bindings’ **Interrogator (device profiles)** and the picker’s **Open in Interrogator (device profiles)** for clipping or awkward wrapping. | Windows WebView2 scaling |
| #107 | Step 5 panel and profile loading | Run `node tools/scripts/open-all.mjs`. Expect zero failures. Build `cmake --build build/native --config Release --target CEditorDeviceProfileTests` and run `ctest --test-dir build/native -C Release -R '^DeviceProfileEngine$' --output-on-failure` for the full GAIA SH-01 vectors. | Windows MSVC |
| #109 | Profile warnings | Build `CEditorDeviceProfileTests` in Release. Run `ctest --test-dir build/native -C Release -R '^DeviceProfileEngine$' --output-on-failure`. In the editor check Yamaha reface DX and TWISTfm open without mapping warnings. | Windows MSVC and WebView2 |
| #115 | Shared messages, if hardware available | On M.Brane 11 check Noise, Decay and Noise Filter. On Mod.Brane 11 check those and M1 and M2 Pitch. If a panel uses one of their eight duplicate IDs ending in 2, use the corresponding original ID. Capture incoming changes separately. Digitone/Keys track CC 13, 14, 16 vs 13+45, 14+46, 16+48 with FX on another channel. SKULPTsynth SE slot sources vs destinations CC 101–108. Electro 3 vibrato vs EQ 117, Organ 3 Upper vs Lower 44 on distinct channels, Wave octave vs mono 17, Wave 2 delay tap vs rate 94. KRONOS/NAUTILUS SGX-2 pan and level vs slot output. See tools/profiles/shared-messages.md for IDs and Jomox duplicate bindings. |
| #110 | Incoming CC and SysEx | Run Release CEditorDeviceProfileTests on Windows. If available, use temporary edits and restore original values. On AX-Edge send Program Tone Portamento Time 127 then TONE (07 0F then 08 00). On GAIA SH-01 use the DPD profile to send Filter Env Depth -1 then 0 (3F then 40). Verify each on the instrument. RD-700GX p11 gives 0..149 in seven bits. Leave sends disabled and capture incoming Arpeggio Style changes around 127/128 if possible. |
| #121, #122, #123 | GAIA Script Editor | On Windows, open Roland GAIA SH-01 and switch to the Script Editor. Check that the Problems list and script badges look as before and update together when you introduce and undo an error. | Installed Windows WebView2 editor |
| #108 | Generated help | Run the full web tests and rebuild the web bundle. In the installed app, open Help → Documentation and move a section to the separate window. Check it opens at the same heading. | Windows WebView2 |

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

## #129: HoSTage's own installer id (Windows, when you package HoSTage)

Neither Claude nor Codex can build an Inno Setup installer. When you next package HoSTage:
1. With the old HoSTage (from CEditor) still installed, run the new installer: it should stop and say to
   uninstall the old one first. A silent install (`/SILENT`) should stop too.
2. Uninstall the old one, run it again: it installs to `C:\Program Files\Modus Operandi\HoSTage`, with
   a Start menu entry under "Modus Operandi".
3. Build a product with Build product: it still installs to its own name's folder, and does not stop.

## #120

The six Attention checks passed here at normal speed and 4× CPU throttling. Include the browser suite in the next normal full run. There is no new platform-specific test.

## #128

In the native INFOrmant window, capture enough messages to scroll. Search for a common value, click Copy and paste into a blank text editor. Confirm the count includes matches outside the viewport. Clear the list and verify Copy disables. Chromium used a simulated clipboard.

## #130

The fixture tests are safe to run with `node CE/web/test/moOldTraces.test.js`. The PowerShell registry reader still needs Windows validation. When ready for the read-only inventory, compare `node tools/scripts/mo-old-traces.mjs` with Installed Apps and add `--json` for structured output. Keep paths private. No removal is implemented. Interim HoSTage builds before #129 may share old identifiers.

## #131

On Windows, from the repository root, run `node --test --test-name-pattern="moves are checked" CE/web/test/renameApply.test.js`. The temporary Git repository should be created and the test should pass. Linux passed with both Git case settings.

## #133 · INFOrmant Stash

Build with `build-informant.cmd`. Save a complete SysEx over 1,024 bytes and check the .syx file against the source. Try the same name twice and check the original survived. Reopen INFOrmant. With #132 installed, choose an isolated test output connected to a MIDI monitor, leave thru off and check Send reproduces the whole message. Use a disposable patch to check Delete and Cancel. Linux tests used a simulated output.

On Windows, save two different patches under the same Stash name. The second save must fail. Compare the first `.syx` byte for byte with its original copy. Also check that Stash refuses `com1`.

## #135 · INFOrmant Interrogate

Leave MIDI thru off. Choose the synth output and open its return input. Use “Who is there?” and verify the identity reply, then disconnect the return and check the two-second timeout. With a profile that explicitly supports a current patch request, reconnect the return, ask for the current patch and check the incoming SysEx. No bank or numbered program request should be sent.

For #135 with a DeepMind set to device ID 3 and a profile default of 0, check that a single reply shows “device ID 3, from its reply” and the request is `F0 00 20 32 20 03 03 F7`. After a new scan with no reply or two replies on that input, verify the displayed ID returns to 0. Also check a Korg minilogue xd on hardware to confirm its identity ID works for its current program request.

## #137 · INFOrmant send timing

With a real synth, queue “Who is there?” behind a long dump known to be safe for that synth. Check the two-second reply window starts after the output accepts the request. A quick reply should count and an earlier unrelated reply should not.

With Thru off, press **Send a test note** and immediately switch from output A to output B. Monitor both ports. A should receive middle C and its release. B should receive neither. Repeat with None, then let a normal test note play for 300 ms.

## #132 and #138 · INFOrmant on Linux (ALSA), with a USB synth

JACK is gone from INFOrmant (2026-12-27), and the container has no sound hardware, so ALSA itself is only exercised on your Linux PC. Build with `cmake -S CE/informant -B build/informant -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/informant && ctest --test-dir build/informant`; three tests should pass, including `INFOrmantMidiLoop`. Then start `build/informant/INFOrmant`:
1. Tick the synth's input and play: notes and knobs appear.
2. Unplug the USB cable: the input says it is waiting. Plug it back in: it reopens by itself, no click.
3. Choose the synth as the output and press **Send a test note**: it plays middle C.
4. Mark the input for thru, with a second program (a DAW, or `aseqdump -p "INFOrmant Out"`) on the output: what you play arrives there.


## #141 · Preview old traces on each PC

Before installing replacements, close the old programs. Run `node tools/scripts/mo-old-traces.mjs` **without `--remove` first** on each PC and read every item. Keep independent backups. Skip the Inno installation and the three temporary WebView2 caches. For each remaining confirmed source directory (including the old Debian package if listed), run `node tools/scripts/mo-convert-copies.mjs SOURCE NEW_FOLDER` into a separate new folder outside the sources. Inspect the copies and skipped entries. The old CEditor data root excludes downloaded toolchains and, on Windows, WebView2. Old conversions without a .mo-conversion.json report need a fresh run. Only when ready, repeat the preview command with `--remove` and one `--copies NEW_FOLDER` per copied source. Review-only items stay untouched. Uninstallers can make irreversible changes.
