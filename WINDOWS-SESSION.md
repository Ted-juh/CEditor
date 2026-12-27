# One Windows test session

Michael, start after the [nine merges](MERGE.md) into `conspire`. **Steps 3 and 4 decide [Decision 1](DECISION-1.md).** Keep the same commit throughout. Mark a blocked check as untested and continue with independent steps.

## 1. Update and run home checks

Open **Visual Studio 2022 x64 Developer PowerShell** in the repository root. Run `git status --short` first. If it lists local changes, save them before switching branches. Stop on any failed command in a block.

```powershell
git fetch origin
git checkout conspire
git pull --ff-only origin conspire
git rev-parse --short HEAD
powershell -ExecutionPolicy Bypass -File .\tools\scripts\home-checks.ps1
```

Keep the dated `home-checks-conspire-*.txt` summary. See [checks by PR](CHECKS.md) for details.

## 2. Install INFOrmant

Use the same shell with Ninja, Inno Setup 6 and the WebView2 Runtime installed.

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-informant.ps1
```

Run the setup file printed at the end under `build\package\installer`. Start INFOrmant, tick an input, then close it. Check `%APPDATA%\Modus Operandi\INFOrmant` in Explorer. Uninstall INFOrmant via Installed apps. Confirm the settings remain. Reinstall and check the input is still selected.

## 3. Real synth · Decision 1

Follow [Try by hand](https://github.com/Ted-juh/CEditor/blob/conspire/CE/informant/README.md#try-by-hand-windows-with-a-synth). Start with Thru off. Close other apps using the synth ports.

1. Open the input. Play notes, then use **Profile…** to choose the matching file under `CE\profiles\test`. Turn a mapped knob. Check its name and value. Reconnect the synth and verify the port reopens.
2. Pick the synth output. **Send a test note** should play middle C. Route a DAW through loopMIDI to the synth. Enable Thru **only on loopMIDI**. Check playback, restart and check the selection. Turn Thru off and confirm forwarding stops.
3. Send a patch dump over 1,024 bytes from the synth. Save it in Stash. Try the same name again and check the first file survives. Reopen and send to an **isolated MIDI monitor** first. Compare the full bytes. Send the dump back to the synth only if you know it goes to the edit buffer and leaves memory slots unchanged.
4. Reselect the synth output. **Who is there?** should show the identity reply. With a supported profile, **Ask for the current patch** should return SysEx. Check the device ID and its source. See [Stash and Interrogate details](CHECKS.md#133--informant-stash).

## 4. Panel Probe · Decision 1

Close the DAWs. From the repository root run the [Panel Probe build](https://github.com/Ted-juh/CEditor/blob/conspire/CE/plugin-probe/README.md).

```powershell
cmake -S CE/plugin-probe -B build/probe -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/probe
ctest --test-dir build/probe --output-on-failure
node CE/plugin-probe/tests/EditorTest.mjs
```

Run [both validators](https://github.com/Ted-juh/CEditor/blob/conspire/docs/plugin-validation.md) with GUI checks.

```powershell
$p = '.\build\probe\plugins'
node tools/scripts/validate-plugins.mjs "$p\Panel Probe.clap" "$p\Panel Probe.vst3" --with-gui --require
```

Copy into your per-user plug-in folders. Back up any existing Panel Probe first. The VST3 copy includes the whole bundle.

```powershell
$root = "$env:LOCALAPPDATA\Programs\Common"
New-Item -ItemType Directory -Force "$root\CLAP","$root\VST3" | Out-Null
Copy-Item "$p\Panel Probe.clap" "$root\CLAP" -Force
Copy-Item "$p\Panel Probe.vst3" "$root\VST3" -Recurse -Force
```

Rescan those folders. In **each DAW**, repeat the [DAW checklist](https://github.com/Ted-juh/CEditor/blob/conspire/CE/plugin-probe/README.md#daw-checklist-for-the-embedded-build) for **CLAP and VST3**. Use a fresh project and downstream MIDI monitor.

- Two independent instances reload at 24 and 72.
- One Touch drag records one gesture. With the editor closed, playback sends channel 1 CC 74 across 0–127. Stereo audio stays unchanged.
- Check 100% and 150% scaling, typing without shortcuts, ten reopens and interrupted drags. In VST3 also deactivate and reactivate mid-drag.

## 5. Release checks · Michael only

In GitHub open [Actions → Release checks](https://github.com/Ted-juh/CEditor/actions/workflows/release-checks.yml). Choose **Run workflow**, select **conspire**, keep the defaults and start it once. Save the run link. The installer job may take about two hours.

## 6. Send back

Use PASS, FAIL or UNTESTED. Include the failing step and exact error text, or the reason a check couldn't run. Repeat the DAW lines per host. Flag any MIDI routing limitation.

```text
Windows version / commit
Home checks — result + summary
Install / uninstall / reinstall — result
Synth + profile — names / reconnect / output / thru / Stash / identity / patch
Probe build / CTest / editor / validators — results
DAW + version / CLAP — result
DAW + version / VST3 — result
Release checks — result + link
Decision 1 — go on without JUCE / keep JUCE / undecided
```
