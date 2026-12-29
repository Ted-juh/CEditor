# Windows checks for Michael · 29 December 2026

Allow about 45 minutes at the PC, plus build time. Use a spare rack and low volume. Save your work first. Step 6 signs you out. Steps 1–6 work on Free. Use just one instrument at a time.

## 1. Merge and build once

Only you merge. If you choose to take the ready PRs, use GitHub’s **Create a merge commit** into **conspire**, one at a time, in this order. Keep the shared commits of the stacked branches.

- [#218](https://github.com/Ted-juh/CEditor/pull/218) → [#219](https://github.com/Ted-juh/CEditor/pull/219) → [#225](https://github.com/Ted-juh/CEditor/pull/225) → [#226](https://github.com/Ted-juh/CEditor/pull/226) → [#227](https://github.com/Ted-juh/CEditor/pull/227) → [#228](https://github.com/Ted-juh/CEditor/pull/228) → [#229](https://github.com/Ted-juh/CEditor/pull/229) → [#230](https://github.com/Ted-juh/CEditor/pull/230)
- [#231](https://github.com/Ted-juh/CEditor/pull/231) → [#232](https://github.com/Ted-juh/CEditor/pull/232) → [#233](https://github.com/Ted-juh/CEditor/pull/233) → [#234](https://github.com/Ted-juh/CEditor/pull/234) → [#236](https://github.com/Ted-juh/CEditor/pull/236) → [#237](https://github.com/Ted-juh/CEditor/pull/237) → [#238](https://github.com/Ted-juh/CEditor/pull/238) → [#239](https://github.com/Ted-juh/CEditor/pull/239) → [#235](https://github.com/Ted-juh/CEditor/pull/235) → [#240](https://github.com/Ted-juh/CEditor/pull/240) → [#241](https://github.com/Ted-juh/CEditor/pull/241) → [#242](https://github.com/Ted-juh/CEditor/pull/242) → [#244](https://github.com/Ted-juh/CEditor/pull/244) → [#246](https://github.com/Ted-juh/CEditor/pull/246) → [#247](https://github.com/Ted-juh/CEditor/pull/247) → [#245](https://github.com/Ted-juh/CEditor/pull/245)

Merge #235 after #239, then #240, then #241, then #242, then #244, then #246, then #247, then #245. Then [#248](https://github.com/Ted-juh/CEditor/pull/248) (the MSVC build fix), then [#243](https://github.com/Ted-juh/CEditor/pull/243), then [#250](https://github.com/Ted-juh/CEditor/pull/250), then [#251](https://github.com/Ted-juh/CEditor/pull/251), then [#252](https://github.com/Ted-juh/CEditor/pull/252), then [#255](https://github.com/Ted-juh/CEditor/pull/255) (MSVC warnings), then [#254](https://github.com/Ted-juh/CEditor/pull/254) last (cleanup script; it removes nothing unless run with --remove and you type REMOVE). Leave `main` alone. If GitHub shows a conflict, stop and give us the PR number.

Close the old apps. Open PowerShell at the CEditor checkout. Run each box separately. Stop if a command fails.

```powershell
git status --short
```

Expect no output. If files appear, keep your work and use a clean checkout.

```powershell
git switch conspire
if ($LASTEXITCODE -ne 0) { throw "Could not switch to conspire" }
git pull --ff-only origin conspire
if ($LASTEXITCODE -ne 0) { throw "Could not update conspire" }
git log -1 --oneline
```

Check that the last merge is there. Keep the short commit ID.

```powershell
.\tools\scripts\build-native.ps1 -Configuration Release
```

Expect **Native build succeeded** and the paths to CONspire and HoSTage. This builds the web page too.

```powershell
ctest --preset native-release --no-tests=error -R 'HoSTage|crRack|cpPerf|ceNativeChild|ceWindowHost|^(WindowsScale|Plugin|VST3Host)$'
```

Expect **0 tests failed**. Look for **ceNativeChild** (#219), **ceWindowHost** (#230) and **WindowsScale** (#232). Report any skipped or missing test. WindowsScale needs the WebView2 Runtime.

## 2. Slide a wide editor out and back · #226 · 5 min

```powershell
$exe = Resolve-Path '.\build\native\CE\hostage\Release\HoSTage.exe'
$env:HOSTAGE_LOG = '1'
Start-Process -FilePath $exe.Path
```

1. In HoSTage load **Massive X VST3** as the only instrument. Play a note. Leave Stage Lock off.
2. Turn on **VST3 pane**. Open the plug-in in the pane. Turn **Fly out on hover** off. Narrow HoSTage until the editor is wider than the pane.
3. Drag the bottom scroll bar right, then left. The editor should slide over the page and back. The pane keeps its width. A strip of the page stays visible on the left.
4. Turn **Fly out on hover** on. Move onto the editor, then away. It should slide out and return about 0.3 seconds after you leave. Turn the option off for the next checks.
5. **#235 · Free or Pro.** Open **Params** for the same part. Drag a knob in the plug-in window, then stop. The matching value and label on the page should follow the drag and settle on the final setting.

## 3. Check the GAIA panel at two sizes · #230, #232 · 10 min

1. Use a **fresh GAIA VST3 export made with the updated player**. An old exported binary cannot prove this fix. Close HoSTage first. Open the export in a DAW. Without a DAW, load the VST3 in standalone HoSTage in a separate test rack. If you only have the GAIA standalone, check its display and mark VST3 untested. If neither is available, report the WindowsScale result and skip the visual check.
2. Open **Windows Settings → System → Display**. Note your original Scale. Set **100%**, then open the editor. Drag a knob near the bottom right. Close and reopen the editor.
3. Repeat at **150%**. With two differently scaled monitors, move the open editor between them too.
4. Expect the panel to fill its window at both sizes. No cropped edge, blank band or offset clicks. After closing it, the host should take keyboard input again. Restore the original scale and close the DAW or panel and reopen the Massive X rack using the same HoSTage build.

## 4. End just the plug-in worker · #234, #236 · 8 min

1. Open **Health → Live plug-in failover**. Note the old settings. Enable **Restore failed plug-ins automatically** and set **First retry** to **0.1 s**. Keep audio running.
2. Open the instrument editor docked. Move a knob, save the test rack and note the value. Press **Ctrl+Shift+Esc**. In **Details**, find **HoSTagePluginWorker.exe** and note its PID. If several are listed, close the other test instances first.
3. End only that worker. Leave HoSTage running. Expect a new PID, playable notes and the editor back in the pane with the setting kept. A light plug-in took about half a second on Linux. Massive X may take longer.
4. Use the part’s **Pop the plug-in’s interface out into its own window** button. Repeat step 3 with the new PID. This time the editor should return floating. Restore the old failover settings.

## 5. Remove the part · #239 · 2 min

Remove the test part while audio is running. Make no other edit. Its worker should disappear from Task Manager on the next refresh. Add the instrument again for the sign-out check.

## 6. Sign out with a changed knob · #236 · 5 min

1. Save and close other programs. Keep this checklist handy. Leave HoSTage open with the test rack. Move a plug-in knob to a distinctive value and write it down. Leave the change unsaved.
2. Choose **Start → account → Sign out**. If Windows warns about unsaved work elsewhere, cancel and save it first.
3. Sign back in. Open PowerShell in the same checkout and launch the same build.

```powershell
Start-Process -FilePath (Resolve-Path '.\build\native\CE\hostage\Release\HoSTage.exe').Path
```

Expect the same rack and knob value.

## 7. Replay without losing the editor · #238 · 5 min · needs Pro, skip if you have none

1. Check **Edition** for **Pro**. If needed, choose **Install a licence…**, paste the contents of your matching HoSTage Pro `.celicence` file and click **Install**. If prompted, choose **Use a seat on this machine**. If the licence is unavailable or rejected, skip this check. Keep licence text private.
2. Keep the instrument editor open and note the worker PID. Open **Performance → Capture → Recorder**. Click **Record everything**, play a few notes and move a knob. Click **Finish**.
3. Leave the same plug-in in place. Click **Instant Replay** on the take. Expect the notes and movement to replay. The editor should stay open and the PID should stay the same. Use a plug-in that saves its state. A missing or refused state causes a reload by design.

## What to report

If anything failed, send the step number, commit ID, plug-in name, expected and actual result, and any failed test name. A screenshot helps for scaling.

## 8. Optional, with the CTRL49 connected · no PR yet · 3 min

Only if your CTRL49 is plugged in. On Linux HoSTage reopens the keyboard's playing inputs after an unplug; on Windows that code does not run yet.

1. Start HoSTage, play a few keys on the CTRL49 and hear the part.
2. Unplug the CTRL49's USB cable, wait 5 seconds, plug it back in.
3. Play again. Expect sound within a few seconds without restarting HoSTage. Report if it stays silent.

## 9. Optional, with the GAIA connected · exported standalone · 5 min

Only when the GAIA is plugged in. This checks that an exported panel really talks to the synth.

1. In CONspire, open the GAIA panel and export it (File → Export). Tick Standalone.
2. Start the exported **Roland GAIA SH-01 Standalone**. Pick the GAIA as MIDI output and input.
3. Turn CUTOFF on screen. Expect the GAIA's filter to move.
4. Turn the GAIA's CUTOFF knob. Expect the knob on screen to follow.
