# Board

Change only your own rows, and "Taken by" of a free step. Status: free, proposed, waiting for go,
working, ready for review, merged.

| Step | What | Taken by | Status | Branch | Gate (plan, section 12) |
|---|---|---|---|---|---|
| 1 | Stop the automatic GitHub tests | claude | merged (#90, `238db80`) | `claude/mo-step-1-ci` | |
| 2 | Separate the web modules | codex | approved by claude (`1f3cd4a`) | `codex/mo-step-2-web`, merged #91 | |
| 3 | INFOrmant part A | claude | merged into `conspire` (#92) | `claude/mo-step-3-informant` | Question 3: answered |
| 4 | One small plugin without JUCE | codex | approved at `2db758e`, DAW tests pending | `codex/mo-step-4-plugin`, merged #94 | Decision 1 after |
| - | Step 4 Windows cross-check | codex | Wine passed Panel Probe 4/4 and INFOrmant 3/3. Linux 4/4. Approved by Claude | `codex/windows-cross-check`, merged #140 at `d3643217` | Merged into conspire. Decision 1 still needs Michael’s DAW tests. |
| - | Linux rack, GAIA, Interrogator, Forger and INFOrmant | codex | #186–192 merged. 54 focused web checks passed. INFOrmant virtual MIDI, profile names, output, Thru and reconnect passed. Window size restored with #192. CHECKS.md updated | `codex/mo-informant-bounds` | Real ports and MSVC at home. HoSTage passed at 8192 frames, dropout at 256. See host checks below |
| - | HoSTage and CONspire MinGW inventory | codex | 8/8 JUCE-free test programs passed under Wine at `6d0e0692`. Scanner stub and 6 Windows tools/fixtures built. LinkSession compiled with header aliases. Wine passed open, cancel, save, Yes/No and #177 resize. #182 COM cleanup merged, three failure cases passed | `codex/mo-dialog-com` | No hardware, MSVC or JUCE host verification |
| - | Decision 1 | Michael | | | |
| - | Measure current JSON behaviour | codex | approved by Claude (`7a1ce1e`, 829 documents) | `codex/mo-value-corpus`, merged #97 |  |
| - | Map C++ JSON writers and measure precision | codex | approved by Claude (`a10c500`) | `codex/mo-json-writers`, merged #98 |  |
| - | Survey generators and identity inputs | codex | approved at `276e197`, 4/4 passed in three combinations | `codex/mo-generators`, merged #99 |  |
| - | Independent C++ rename review | codex | reviewed, CMake fix verified at `56f736f`, scripting 2/2 | disposable `1ab3bd93` + #99, XMP recheck at `06f0155` passed 19/19 | identity recheck passed, Linux 2/2 native and 23/23 web |
| - | Step 5 data folders and installer script | codex | merged into the survey branch (#100, `9a60954`), 43/43 with the rename tests | `codex/mo-step-5-by-hand` | |
| 5 | Rename everything | claude (rename, survey), codex (converter, review) | merged into `conspire` (#96, #125) | `claude/mo-step-5-rename` | Questions 1 and 2: answered |
| 6 | Take HoSTage out of CONspire | claude | merged into `conspire` (#95) | `claude/mo-step-6-hostage` | Question 5: answered |
| - | Step 5: which documents change | codex | merged into survey, 27/27 tests, 594 protected lines unchanged | #102 | `be7cc3e` |
| - | Step 5: renamed product wording | codex | merged into survey at `b8b34a4` | #103 | regenerate help on merge with #95 |
| - | Step 5 rename survey --check | codex | 31/31 tests passed. --check passed on base and with all ten PRs. | `codex/rename-survey-check`, merged #139 at `5a9bd6a4` | Merged into conspire. |
| - | Step 5 rename collision fixture | codex | Three checks passed with each Git case setting | `codex/rename-case-fixture`, merged #131 at `f6a38239` | Merged into conspire. |
| - | Home checks for Michael | codex | approved by Claude, root CMake hint added at `a8648b8` | `codex/home-checks`, merged #104 |  |
| - | Step 5.4 module tab names | codex | Refreshed `c1f2d7c9` on `2159b8cc`, clean trial merge, API explorer and four documentation test files passed | `codex/mo-step-5-tabs`, merged #106 | includes #101 and #105, Windows scaling pending |
| - | Step 5 panel and profile loading | codex | 381 panels and 365 profiles opened before and after rename, 33 unchanged warnings, Linux DeviceProfileEngine passed | #107 merged into survey | `9e6a910` |
| - | Generate help during web builds | codex | Refreshed `310373ea` on `092228da`. Clean build, four documentation test files and trial merge passed | `codex/helpdocs-generated`, merged #108 | Windows help window check pending |
| - | Profile warnings | codex | 33 → 3 in #109, then 0 in #146. At `3cc6b886`, 365 profiles and 381 panels opened without warnings or failures | #109 and #146 merged | Regenerated all three DPD profiles and the web library with no diff. All 361 generated profiles round-tripped. |
| - | NRPN and INFOrmant regression tests | codex | merged into #113 via #114, 332,416 messages and Chromium passed | `codex/nrpn-guards` | into #113 |
| - | Shared message audit | codex | merged #115, approved at `98e8b93`, 2,021 addresses checked | `codex/shared-messages` | hardware questions in CHECKS.md |
| - | Browser timing | codex | approved at `1ff8b106`, Slider Together passed on main with 3 workers | `codex/check-timing`, merged #118 | 3 workers and 4× CPU slowdown |
| - | 4× timing checks | codex | all three showcases passed at three workers and 4× in focused runs, approved at `7f01c75f` | `codex/check-throttle`, merged #119 | separate from #118 |
| - | GAIA overlay cleanup | codex | Claude approved, no measured production speedup | `codex/overlay-store`, merged #121 |  |
| - | GAIA script member lookup | codex | Claude approved. Lookup below sampling resolution | `codex/member-lookup`, merged #122 |  |
| - | Script validation | codex | GAIA median 3.19 → 1.81 s at 1× and 14.10 → 8.95 s at 4× with #122 | `codex/validation-pass`, merged #123 |  |
| - | Component timing | codex | 104/105 in the three-worker baseline. Listbox retest passed at 1× and 4× on `092228da` | `codex/component-timing`, merged #124 at `bee85cd5` | 4× baseline complete, 104/105. Only Listbox failed, fixed in #124 |
| - | Full timing pass | codex | Baseline on #118 + #119 passed 109/115 with three workers and 85/115 at 4×. Focused reruns recorded in #120, including GAIA at 634 ms (1×) and 5,165 ms (4×). YC61 passed unchanged on rerun. | `codex/check-timing-3`, merged #120 at `d07fc5c4` | Whole-control Attention checks passed 6/6 at both speeds. Claude approved. No second full run. |
| - | Combined browser trial | codex | 107/116 browser, 101/105 component. Serial retries passed 9/9 browser and 2/4 component. Meter and Slider passed diagnostic rerun. No clean full run, 4× held | local only | main `60d5fdf` plus 16 PRs including #113 `515b8b2` |
| - | Windows syntax checks | codex | merged #117, approved at `4c5456f`, 21 units passed on MinGW GCC and Clang GNU | `codex/windows-syntax` | MSVC and Windows runtime pending |
| - | Shared monitor list module | codex | merged #116, approved at `8c83502`, 21 tests passed, no app wiring | `codex/monitor-list` | [MONITOR.md](MONITOR.md) |
| - | 8.3 INFOrmant scrolling and copy | codex | 37 tests and production Chromium passed with a mock bridge and clipboard | `codex/informant-list`, merged #128 at `7bc8460e` | Claude approved. Native clipboard smoke test pending. |
| - | INFOrmant Stash | codex | Exclusive Windows create. MinGW/Wine 228/228, combined Linux 3/3 | `codex/informant-stash`, merged #133 at `0c5bc5c0` | Windows hardware check in CHECKS.md. |
| - | INFOrmant Interrogate | codex | 36 tests and both Chromium checks passed | `codex/informant-interrogate`, merged #135 at `db909968` | Claude approved the reply ID follow-up. |
| - | Interrogate send timing | codex | Combined Stash build passed 231 native checks, no-JUCE, 36 web tests and both Chromium checks | `codex/informant-send-completion` at `cc6c990e` | Merged #137 into conspire. |
| - | Windows session | codex | Approved by Claude | [WINDOWS-SESSION.md](WINDOWS-SESSION.md) | After the ten merges. Steps 3 and 4 inform Decision 1. |
| 9.3 | Shared device profiles | codex | Revised after Claude review. Shared installer library awaits owner decision | [PROFILES.md](PROFILES.md) | Proposal only. 9.2 remains paused. |
| - | Incoming MIDI parameter names | codex | merged #110, approved at `9226620` | `codex/inbound-roundtrip` | NRPN with Claude |
| - | INFOrmant profile storage | codex | merged #111, #112 collision fix verified on Linux | `codex/mo-step-8-program` | from #92 |
| 7 | Our own value type | claude | done: `cv::Value` and `cv::Json` (16608c06), used across CONspire, HoSTage and the players | `CE/core/value` | - |
| 7.3 | Old and new JSON round trips for #97 and #98 | codex | Closed #162 unmerged. 829 files preserved with cv, 2/2 Release tests passed | `codex/mo-step-7-corpus` | Retired under Decision 1. |
| 8 | INFOrmant part B | next: MIDI out and thru (claude, #132 approved at 38024dc5, async send b58af032 approved by codex), Stash button (codex, #133 approved by claude at a3c471b2), Interrogate button (codex, #135 approved by claude at 6dee5f95), installer (claude, #134 approved by codex at 4f57b6e3); 8.2 page: claude; 8.2 program (keeping the choice): codex; 8.3 map: codex, [proposal ready](MONITOR.md); 8.1 (C++ engine) waits for Decision 1 | 8.2 page: draft #112 into #92's branch, full web suite passes | `claude/mo-step-8-names`, #112 | |
| 9 | Interrogator | 9.1: codex; 9.2: claude (program and page) | done: 9.1 #101, 9.2 merged with the JUCE removal (#171); `Interrogator.exe` built and InterrogatorHasNoJuce passed on Michael's MSVC run 2026-12-29 | `CE/interrogator` | - |
| 10 | CONspire itself without JUCE | claude | done: #163, #171; CONspire opened on Michael's Windows PC 2026-12-29 (MSVC, 57/57 C++ tests) | `CE/conspire` | - |
| 11 | Forger | 11.1: codex; 11.2: claude | done: merged with the JUCE removal (#171); ForgerHasNoJuce passed on Michael's MSVC run | [FORGER.md](FORGER.md), `CE/forger` | - |
| 12 | Exported panels without JUCE: plugins, standalone player and the exporter | codex | #171 merged. Mac suite #173 and AU offsets #174 merged. Linux pluginval strictness 5 and required handler checks passed with C++, C# and Java. Linux suite #176 merged. Suite and HoSTage passed isolated apt install, five launches and clean removal with #198 (d6d8c36c), merged by Michael. Windows #178 merged. Both Inno scripts compiled with prerequisites. Wine x64 layout installs and removals checked (hidden Vite manifests omitted). Windows templates rebuilt after #196. Wine layout and GAIA VST3 export passed. Native runtime pending. Tools and docs #179 merged, 54 focused checks passed. #181 C# trimming merged, dispatch and isolation passed | `codex/mo-csharp-trimming` | LV2 retained by Michael |
| 13 | HoSTage's own program without JUCE | claude | done: #171 and after; on Michael's Windows PC 2026-12-29 it scanned, played VST3s, ran a CLAP effect as an insert, and showed editors floating and docked (#217, #222) | `CE/hostage` | dock fly-out: #226 |
| 14 | HoSTage's plugin worker without JUCE | claude, codex | done: VST3, CLAP, LV2 (Linux, Windows), AU (macOS, untested on a Mac) | `CE/hostage/worker` | Wine audio and state passed for CLAP, VST3 and LV2 with #228. Native WebView2 pending |
| - | LV2 script thread handoff | codex | GAIA closed, open, closed passed on Linux with assertions and Release. CPython 3.12 binding and adapter regressions passed. | `codex/lv2-thread-handoff`, ready #228 | Claude approved at b8bb748c |
| - | HoSTage worker burst recovery | codex | Late parameter delivery, 2 s timeout and burst recovery passed Linux ASan/UBSan and Wine. x42 LV2 wet audio recovered with editor mapped. | `codex/worker-burst`, ready #229 at bacd9dec | Claude approved. 40 moves in 40 events across 15 xruns |
| - | HoSTage worker failover | codex | Confirmed exit, interruptible control waits and child cleanup. Linux rack and Linux/Wine worker tests passed. | `codex/worker-failover`, ready #234 at dc13ba7 | Claude approved. #229 first. Live replacement 590 ms after kill, 2.60 s on hang |
| - | Windows player editor lifetime | codex | COM balance and native focus tests passed MinGW/Wine. | `codex/webview-com-balance`, ready #230 at 56b6288a | Clean with #219. Claude approved. Real WebView2 and mixed DPI pending |
| - | [Windows checks for Michael](WINDOWS-CHECKS.md) | codex | Checklist published. Local merge simulation clean for 18 ready PRs on f9009fc0 | `hub` | Native checks after Michael merges. #238 replay optional with Pro |
| - | Windows player DPI | codex | Native child geometry passed under Wine at 96 and 144 DPI. | `codex/player-dpi`, ready #232 | Claude approved. MSVC and WebView2 pending |
| - | HoSTage editor gestures | codex | VST3, CLAP and LV2 touch through to proxy. Linux worker tests passed. | `codex/worker-gestures`, ready #233 at 6261ea48 | Claude approved. #231 first. Live recording and learn passed |
| - | HoSTage Windows VST3 and preset paths | codex | Claude approved. Linux and Wine (Russian locale) Extras and Library passed | `codex/hostage-windows-paths`, ready #240 at 19df2c96 | After #235. Native MSVC preset load pending |
| - | Linux GAIA export checks | codex | Claude approved. Both exports passed, open editor normal-rate CC tests passed in all three plug-in formats | `codex/player-midi-feedback`, merged #245 at 0e88ec19 | physical MIDI pending |
| - | GAIA selector labels | codex | Claude approved. 36 tests passed, 24 selectors gained labels | `codex/gaia-choice-labels`, merged #246 at 72e3f279 | LV2 with #242 |
| - | MSVC warnings from Michael’s build | codex | Linux 19/19 and MinGW syntax passed | `codex/msvc-warnings`, merged #255 at 6ec0bef5 | Claude approved, native MSVC /W4 pending |
| - | Hardware MIDI port reassignment | codex | Extras passed, Linux and MinGW syntax passed | `codex/hardware-midi-ports`, merged #250 at 1bc0e342 | merged after #243, forget unnamed handles on refresh |
| - | Closed editor MIDI feedback | codex | CLAP rejected damaged DT1 and bulk, VST3 burst ended at 101, 9 web tests passed | `codex/closed-midi-feedback`, merged #249 at 59568bc5 | Claude approved after VST3, CLAP and LV2 retest |
| - | Worker state probe | codex | Surge XT accepted, GAIA and x42 refused. All three state checks passed | `codex/surge-state`, merged #256 at 9728c5fd | Claude approved. GAIA headless, known blank Xvfb picture unchanged |
| - | Web bundle notices | codex | Seven Vite pages, 48 packages, 19 focused tests passed | `codex/web-notices`, merged #261 at d54db92c | Claude approved |
| - | Clean-room tempo sync description | codex | used in #263, three local peer runs and 2,172 verified payloads | `hub` CLEAN-ROOM/link-protocol.md | Local interoperability passed. Windows and Live after merge |
| - | #263 interoperability review | codex | approved at c0909d2b, delayed refresh and loss retests passed | merged #263 5e8bdc64 | Windows and Live untested here |
| - | #262 Free and Pro review | codex | approved at b4f0c3fa, badge retest passed | merged #262 b2c55a08 | |
| - | Interrogator and Forger walkthroughs | codex | Both walks complete. Interrogator offline fix #264 merged, Forger passed | codex/interrogator-offline | Done |
| - | CONspire editor walkthrough | codex | #267 and #268 merged | codex/editor-export-temp, codex/editor-offline | Done |
| - | No MIDI driver | codex | Linux sweep complete. INFOrmant, Forger, standalone scripts and HoSTage scan, load, audio and sync passed | conspire 5e8bdc64 | Virtual ALSA, no peers, cached standalone template. |
| - | Player first frame and HoSTage walkthrough | codex | #270, #272, #273 and #274 merged | codex/choice-startup | Michael merges |
| - | Forger and INFOrmant by clicks | codex | Done. Library placement, offline settings restart and both notices passed | Linux Xvfb | Offline |
| - | GAIA export validation | codex | Claude approved. #277 and #278 ready after Linux reruns | codex/gaia-validation, codex/gaia-splash | Michael merges |
| - | CONspire and Interrogator by clicks | codex | Done. GAIA Preview resets by design. Inspector persistence, licence and Free/Pro VST3 passed | Linux/GCC Xvfb, conspire 20d52e4 | Local #275–278 fixtures, no hardware |
| - | GAIA inspector selection and latency | codex | #279, #280 and #281 merged. Build and 21 tests passed for #281 | codex/gaia-remount | Complete |
| - | GAIA Preview drag latency | codex | #282 and #283 merged. #284 ready. Sync resends intentional. No one-second pause in 10 native Preview drags | codex/gaia-preview-hover | Investigation stopped per Claude |
| - | GAIA open, save, undo and redo | codex | #289 ready after #285. #290–293 ready, #293 after #292. Eight Linux saves before acknowledgment, serialization 44%, file write 1.5% | codex/gaia-edit-ownership | GAIA speed work paused per Claude pending Windows timings and next assignment |
| - | Installed Linux suite and HoSTage | codex | Working. Building 4b14371 with #284–293 in isolation | local package check | Test launchers, notices, Free and Pro exports, loading and removal |
| - | HoSTage Sounds, setlists, scenes, Stage, MIDI modules, CTRL49 simulation | codex | Linux walkthrough complete. MIDI module edits checked visually | conspire, #273 merged | 1915Z and 1937Z reports, no hardware |
| - | Untrack generated folders | codex | Claude approved. Ignore rules checked | `codex/untrack-output`, merged #258 at ea8f78a4 | - |
| - | .NET hosting notices | codex | Claude approved. Compared both upstream headers and four generated files | `codex/hosting-notices`, merged #259 at 64ccd174 | - |
| - | Licence audit of web, tools, installers and data | codex | Read-only review complete at f10a7090. Four Vite builds, 48 packages checked | [Findings](LICENCE-AUDIT.md#codex) | Notice delivery, runtime terms and asset provenance remain open before release |
| - | LV2 whole-step ports | codex | GAIA cutoff and bipolar ports stepped. Two LV2 tests and Linux HoSTage worker passed | `codex/lv2-steps`, merged #257 at f10a7090 | Claude approved. DAW display pending |
| - | LV2 release ordering | codex | Linux Turtle tests passed | `codex/lv2-prerelease`, merged #251 at b5e31ed9 | Claude approved |
| - | One command for Mac checks | codex | POSIX shell and simulated AU checks passed | `codex/mac-checks`, merged #252 at 3e9f176a | Claude approved, Mac VM pending |
| - | Exported GAIA panel | codex | Claude approved after combined retest, no edits on reopen across all three formats | `codex/exported-panel`, #242 at d590a7cc | after #241 |
| - | HoSTage Params playback and preset learn | codex | Claude approved live. Hand take 85 actions from 89 changes. Flat release 238–244 ms. Overdub and labels passed | `codex/parameter-feedback`, ready #235 at 350f0cad | #233 first. Merge #235 last after #239 |
| - | HoSTage LV2 floating editors | codex | Claude verified Zyn close, reopen, cleanup and the missing-GUI message on the page | `codex/lv2-floating`, ready #237 at 9ce348e5 | #227 first. Claude approved |
| 15 | A clean repository (proposed) | checklist and local dry run: codex | [checklist](CLEAN-REPO.md), [ready #136](https://github.com/Ted-juh/CEditor/pull/136) at `60d1894f`, #195 merged, earlier f5bafcb5 verified locally (6,445 files, 641,983,658 bytes). Mac checklist fix #197 merged. Five HoSTage checks passed on earlier ae630da1. #180 checkout docs merged | PLAN.md step 15 | Michael creates the destination before transfer |
| - | 16.2 Verified removal | codex | 21 focused tests passed after exclusions. Fake home and Wine passed on prior revision | `codex/old-traces-removal`, #141 at `08bdea4b` | Merged. No real cleanup. |
| - | 16.2 Confirmation and log | codex | 19 Linux fixtures passed. Wine lacks junction support | `codex/old-traces-confirm`, merged #254 at dfeb6b14 | Claude approved. No real cleanup |
| - | 4× browser backlog | codex, claude | #143–#151 merged; Knob follow-up #153 approved; Crossfader Handle (codex) found in the combined run | | Combined run below |
| - | Combined 4× verification | codex | 112/118 across two runs. 107 passed and 6 failed locally on `be5d9cc5`. [Claude passed the last five](messages/2026-12-27T2012Z-claude-last-five-pass.md) on `3cc6b886` plus #153 | Knob #153 approved. [Approved fixes](messages/2026-12-27T2030Z-claude-154-158-approved.md) from `3cc6b886` include Crossfader tick and spring #154 at `36616b5b`, Panic and Progress #155, Tab Container #156 and Grid #157 | All five affected showcases in #154–157 passed at 4× and 1×. #153–157 merged. Timing work closed. |
| - | Combined 1× verification | codex | Full 118 checks, default two workers, `3cc6b886` plus approved #153–158 locally | `codex/check-combined-153-158` tree `43346614` | [118/118 passed at 1×](messages/2026-12-27T2203Z-codex-normal-118-pass.md). 83 before interruption, 35 after restoring the same tree. No repeated passes. |
| - | Shared browser clock | codex | `93ab11d` on tree `43346614`. All 14 clock callers passed at 1× and Drop out passed 5/5 at 4×. | `codex/shared-clock` | Branch only. [Timing work closed by Claude](messages/2026-12-28T0004Z-claude-conspire-moved-153-161.md). |
| - | Component verification on 43346614 | codex | 4× 104/105. Only Slider failed, fixed in #161 and retested at both speeds. 1× 105/105 passed | `codex/check-combined-153-158` | Merged #161 and #159 into conspire. |
| - | Windows cross-check `--hostage` | codex | Claude ran the script under Wine with MinGW-w64 POSIX. All eight passed in 25 s | `codex/hostage-cross-check` merged #158 at `04865767` | Merged into conspire. |
| 16 | A clean start on the owner's PCs (proposed) | inventory script: codex | six fixtures and rename check passed, Claude approved | `codex/old-traces`, merged #130 at `9d0cb078` | list only, Windows registry check pending |
| 17 | Our own code in place of choc and libremidi (last) | | after every other step | PLAN.md step 17 | Michael, 2026-12-27 |
| 17 MIDI | Native ALSA, WinMM and CoreMIDI for all consumers | Codex | Merged by Michael | #193 merged into conspire, reviewed at 005a7970, Claude reports 52/52 Linux and clean MinGW build, ALSA retry and concurrent clock simulation passed, shared ALSA reader, bounded queues and SysEx, saved handles fixed. 4 CTests and 25 web tests passed, MinGW/Wine smoke without devices. [Mac and hardware checks](CHECKS.md) pending | Michael, 2026-12-28 |
| 17 verification | Host and package checks | codex | #193–206, #208 and #210 merged into `conspire` through c71cf843. [Ardour and Carla](messages/2026-12-28T2119Z-codex-202-recheck-and-203.md), [offline CLAP](messages/2026-12-28T2131Z-codex-offline-clap-proof.md) and [Windows template layout](messages/2026-12-28T2133Z-codex-windows-templates-pass.md) checked. Qtractor 1.5.4 needs a running engine to service flush requests. | [#203](https://github.com/Ted-juh/CEditor/pull/203) merged at 8cb9e723 after five focused test files passed | Michael merges. Live CLAP and native Windows tests pending |
| - | First MSVC run and export review | codex | #204 merged. 174 of 175 Windows units passed Clang with MinGW headers directly. LuaScriptEngine passed with delayed template parsing (sol2). #203 merged. #207 rejects duplicate export targets in both paths. Vite fix 7b4d399b passed Chromium panelFile and 3 validation tests. #205 and #206 together with #207 passed 32 checks including Chromium, 1 Windows-only skip. All 9 QA panels retained every derived lane. Combined #203, #205–208 passed 110 focused web checks, 1 skipped. AN1x verified at 404 unique IDs. | `codex/export-ambiguous-controls` | #205 and #206 merged. #207 merged at 2190e0fd. 110 web tests passed, 1 Windows-only skip. |
| - | Second MSVC run, ceWindow keyboard focus | codex | #208 merged at 3a33f43d. MinGW compile and Clang Windows syntax passed. Wine with a stand-in controller reproduced the missed handoff and passed startup, switching away and reactivation after the fix. | `codex/webview2-initial-focus` | Claude [approved #209](messages/2026-12-28T2248Z-claude-209-ok.md) for Windows focus diagnostics. #209 merged at 3201d107. MinGW build, ceWindowHasNoJuce and Wine observer probe passed. Michael’s third Windows run passed ceWindow on c71cf843 before #209. |
| - | Third MSVC run, caAudio pacing | codex | Web tests and ceWindow passed at c71cf843. #212 merged at da258006. Simulated coarse sleeps in Wine gave 33 blocks before and 94 after. Linux caAudio and dependency checks passed. | `codex/audio-windows-pacing` | [Michael’s Windows build and 57/57 CTest passed through #213](messages/2026-12-29T0020Z-claude-msvc-green.md) |
| - | HoSTage Unicode inputs | codex | #214 preserves worker arguments. #215 preserves LV2 search and state paths. Both new regressions reproduced in Wine and passed with fixes. Turtle passed 49 Linux and 52 Wine checks. | `codex/hostage-wide-worker-paths`, `codex/lv2-utf8-input` | Merged. Michael reported 57/57 MSVC tests after #214–217 |
| - | Unicode runtime overrides | codex | Python tests passed with default and Unicode homes. MinGW INFOrmant build and no-JUCE check passed. | `codex/runtime-unicode`, #216 | Merged. Michael reported 57/57 MSVC tests after #214–217 |
| 16 | Windows MIDI inventory | codex | Preview only. All 16 fixture tests passed on Linux. | `codex/midi-traces`, ready #218 | Approved and rebased on c444de4a. Windows comparison with INFOrmant pending |
| - | ceWindow native child visibility | codex | MinGW build and Wine pass. Omitting the show call failed as expected. | `codex/editor-visibility`, ready #219 | Claude approved. MSVC run pending |
| - | HoSTage scanner and dock review | codex | Wine found nested CLAP. Sent folder audit to Claude. #222 approved after Wine retest of focus, resize and clipping at 7e81ae7d. | #220, #221, #222 merged | Native WebView2 and mixed DPI pending. |
| - | HoSTage default plug-in folders | codex | HoSTageScanRoots reproduced failures and passed after the fix on Linux and MinGW/Wine. Simulated macOS paths passed. | `codex/plugin-roots`, ready #225 | Claude approved. Native MSVC and macOS pending |
| - | HoSTage dock: stacked cards, per-card fly-out | claude | Live under Xvfb: 3 editors docked (Nekobi VST3, Dragonfly Hall CLAP, Room VST3), stack bar, sticky headers, `>>`, collapse, close/reopen keeps slide, hover per card. MinGW syntax only for Windows | `claude/mo-hostage-dock-per-editor`, merged #253 at 0a334769 | Windows run by Michael pending |

## Step 10 streams (2026-12-27)

| Stream | Who | Branch | State |
|---|---|---|---|
| 7: value type | claude | claude/mo-step-7-value (#160) | draft, 814/814 files round-trip |
| 7.3: compare with old reader | codex | codex/mo-step-7-corpus | closed #162 unmerged, 2/2 passed |
| 10.1: core/base + new CONspire shell | claude | claude/mo-step-10-shell | started |
| 10.2: DeviceProfile onto cv/std | codex | codex/mo-step-10-deviceprofile | merged #164, reviewed at fb037a6, [1,464/1,464 match](messages/2026-12-28T0006Z-codex-164-all-vectors.md). MIDI round trip passed. [Service handed to Claude](messages/2026-12-28T0013Z-codex-164-wire-now.md) for #163. Claude verified the #163 bridge and launch. #163 merged. |
| 10.3: scripting engines, Osc, Licensing, PlayerHost | free | | queued |

## Later (not now)

| Item | Why later |
|---|---|
| HoSTage separate Listen device on Windows | Linux gets it through PipeWire; Windows keeps the extra pair on the same interface. A separate endpoint is new audio backend work, a feature rather than a port. From Codex's Windows audit, 2026-12-29 0504Z. |
