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

When a row is done, tell either agent "#NN checked" (or what failed) and we update it.
