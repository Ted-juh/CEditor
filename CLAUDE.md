# CLAUDE.md

Working notes for Claude Code in this repository. Read this before touching anything, and read
[the CI section](#ci-is-free-here-and-that-is-not-a-licence-to-iterate-against-it) before you push.

---

## CI is free here, and that is not a licence to iterate against it

**This repository is public, so GitHub Actions costs nothing.** Standard GitHub-hosted runners are
free and unmetered on public repositories, and `windows-latest` is a standard runner. There is no
allowance to exhaust and no 2× multiplier to pay.

Checked rather than assumed, on 2026-08-23:

- The repo API reports `"private": false, "visibility": "public"`.
- `GET /repos/Ted-juh/CEditor/actions/runs/32562104194/timing` — run #161, a full Windows build
  that took 21.9 minutes of wall clock — returns `billable.WINDOWS.total_ms: 0`. Nothing to bill is
  what zero billable milliseconds means.

### Why this file used to say the opposite

It is worth recording, because the claim was emphatic and somebody will be tempted to put it back.
Commit `e91a55f` (2026-08-21) introduced a section headed "CI minutes are a hard budget", stating
that the allowance was "close to exhausted" and that Windows runners "bill at 2× minutes". The
second half is true of private repositories and irrelevant to a public one.

Whether the repo was private then and has since been flipped, or whether the allowance was asserted
without checking visibility, is not recoverable from here — GitHub does not expose a history of it.
Either way the rules were derived from a cost that is not being charged today, and the lesson is the
same in both cases: the premise was never in the file, only the conclusion, so nobody could check
it. That is why the evidence above is written down with the run number in it.

**The condition that brings it back.** If this repository is ever made private, all of it becomes
true again the same minute — Windows at 2×, a monthly allowance, and a hung run at
`timeout-minutes: 90` costing 180 minutes. Larger or custom runners bill even on a public repo. If
either changes, restore the budget framing; until then, do not reason about CI as if it were
metered.

### The rules that survive, and what actually justifies them

Most of the old rules were right for the wrong reason. A CI run costs no money and still costs
sixteen minutes of somebody's attention (four jobs side by side; `ci.yml`'s header has the timings)
and a main branch that may be broken while they wait.

1. **Verify locally, then push.** Unchanged, and it was never really about minutes: a red run is
   sixteen minutes of *your* wall clock before you learn anything, and everything except the
   Windows-only targets runs on this machine — see [Local verification](#local-verification).
2. **Batch your commits.** Commit locally as often as you like. Push when the change is *finished
   and locally green*. One push per completed change keeps the run history a record of changes
   rather than of keystrokes.
3. **Do not iterate against the runner.** `concurrency: cancel-in-progress` is set, so a second
   push kills the first run mid-flight. Pushing three speculative fixes does not get you three
   answers — it gets you one, sixteen minutes later, and you will not know which fix produced it.
4. **Use `[skip ci]` for changes that cannot affect the build.** Markdown and docs, comments,
   `.gitignore`, `LICENSE`, review notes. Not a saving any more — a signal-to-noise one. A run
   history where every entry means something is a history somebody reads.

   ```
   git commit -m "docs: correct the export gate ordering [skip ci]"
   ```

   GitHub honours `[skip ci]`, `[ci skip]`, `[no ci]`, `[skip actions]` and `[actions skip]` on
   `push` and `pull_request` events. What counts is the **head commit of the push** — so if you are
   pushing several commits, the marker must be on the last one. Never put it on the final commit of
   a change that does need verifying; a skipped run on real code is worse than no run, because it
   looks green.
5. **When CI is red, reproduce it locally before pushing a fix.** Read the job log, make the
   failure happen here, fix everything you can see, then push once. You may now push a second time
   without it costing anything, which is exactly why the discipline has to come from somewhere
   else: a fix you have not reproduced is a guess, and guessing at sixteen minutes a turn is slow
   however free it is.
6. **Do not widen CI without asking.** Kept, with a different justification — not cost, but that
   the shape of the project's automation is the owner's call, and every job added is time on
   every future PR. No new workflow, no extra job, no build matrix, no `schedule:` trigger, no
   `push:` on all branches, no self-hosted anything. Propose it and wait.

Dropped outright: the old rules 3 and 4 (never push WIP to a branch with an open PR; open the PR
last). Both existed only to avoid paying for runs. Push work in progress and open a draft PR
whenever it is useful — a draft still runs CI in full, and that is now a feature.

**Release checks are run by hand.** `.github/workflows/release-checks.yml` holds the three checks
too slow for every PR: a plug-in with C++, C# and Java handlers exported the way an installed
CEditor exports one (its provisioned MinGW clang, JDK and .NET), loaded by pluginval and checked for
every handler having run; the installer packaged end to end, uploaded as an artifact; and the
Blender add-on (`tools/blender/ceditor_layers.py`) held to Blender's own renders of a knob and a
fader by `tools/blender/test_ceditor_layers.py`, on Linux with Ubuntu's Blender 4.0.2. It has no
push or PR trigger and must not get one (rule 6); start it from the Actions tab before a release, or
after a change to the exporter, the native-handler loader, the packaging or the add-on. The handler
half runs locally too: `tools/scripts/nativeHandlers/probe-panel.mjs` says how. So does the Blender
one, in two or three minutes: `apt-get install blender`, then
`blender -b --factory-startup --python tools/blender/test_ceditor_layers.py -- <out-dir>`; add
`--fixture` to regenerate the web suite's `CE/web/test/fixtures/blender-knob.psd` and its
references after changing what the add-on writes.

**Do check the premise if something feels off.** `visibility` on the repo API and
`billable.*.total_ms` on a run's timing endpoint are the two facts this section rests on. They take
a moment to look up and they beat inheriting an assumption, which is the whole lesson of this
section.

### What actually needs CI

Less than this file used to claim, and the difference matters — "it needs Windows" was doing a lot
of work here as an excuse not to check anything at all off it.

**Only two things genuinely need the runner:**

1. **Nothing in the link any more.** `dwmapi` was the one library, and it is now linked on
   Windows only; the app links and runs here (see [The app runs off Windows](#the-app-runs-off-windows)).
2. **MSVC's opinion of the source.** Not a formality — commit `ba41774` fixed a `C3861` that both
   GCC and Clang accept, caused by a function sitting behind the wrong `#if`. A clean local
   compile is a strong check and is not a substitute for this.

**Everything else builds here**, and did all along:

- All thirty translation units of the `CEditor` target, `Main.cpp` included, with the real app
  defines (`JUCE_WEB_BROWSER=1`, `JUCE_USE_WIN_WEBVIEW2=1`) — and now the link and the run.
  WebView2LoaderStatic.lib even goes through the linker without complaint.
- `juceaide` and the generated binary data. The vendored `.exe` runs under Wine and bakes
  `BinaryData.h` correctly. See [the app runs off Windows](#the-app-runs-off-windows).

So a change to `CE/src/**` that never gets compiled locally is a choice, not a limitation. Compile
it first; the run then confirms the two things above rather than telling you something a local
build would have told you sixteen minutes sooner.

---

## Local verification

Run these instead of pushing. Nothing here needs Windows — every command below was run on a plain
Linux container, and the notes about what breaks there are from that run, not from guesswork.

### Web (what CI's `web-tests` job runs, and the build its other two start from)

```bash
cd CE/web
npm ci
npm run test:all     # node --test suite + script-export validation
npm run build        # the bundle, and with it dist-embed/: what the player and host pages reach,
                     # gzipped, which CMakeLists embeds as PlayerWebData
```

The node suite takes about three and a half minutes here. `validate-script-exports` reports
`SKIP` for any language whose toolchain is absent (commonly Lua and C#) — a skip is not a
failure, but do not read a run full of skips as coverage.

`npm run test:browser` additionally drives Playwright over the built bundle and the editor's dev
server: 113 checks, run by `browser-checks/runAll.mjs`, which reports every failure rather than the
first (`node browser-checks/runAll.mjs effectsTab` runs one). CI runs them on Windows, in a job of
their own beside the web tests and the C++ build; run them locally when you touch rendering, the
docks, the player inbound path or the learn chips.

**A check that fails only through `runAll.mjs`, once on each worker, has met a stale Vite cache.** Each worker keeps a dependency cache (`node_modules/.vite-checks-*`), which Vite rebuilds only when the lockfile or its config changes. A package import that is new since then (an icon, on 2026-12-14: `lucide-svelte/icons/sun-dim` in the two parts editors) is found when the page first asks for it, and Vite reloads the page under the check, which then waits three minutes for a button that is gone. Delete those folders and the next run scans afresh. CI starts with none, so it does not happen there.

**`runAll.mjs` alone does not rebuild the bundle.** Most checks load `dist-scenery/`, which only
`npm run test:browser` builds. Changed the source and running one check? Build first —
`npx vite build --config browser-checks/vite.config.mjs`, about 45 s — or the check runs the code
as it was. On 2026-11-26, a single `scenePlayback` run here tested the scene runtime from before a
change, while CI failed the same check on the change itself.

**Both browser runs go side by side** (`browser-checks/parallelSlots.mjs` says how): half the logical
processors as workers, at most eight, each with a dev-server port and a Vite cache of its own, so
eight here and two on CI's four cores, where the browser-checks job asks for three
(`CEDITOR_TEST_JOBS=3`): measured 2026-12-10 on four cores, all 106 checks took 28.2 min on two
workers, 20.6 on three and 17.2 on four, where four failed for want of CPU. A check that fails only
with others beside it is usually waiting on a fixed pause or on how fast input arrives; make it
wait for what it means (`pointerGestures.mjs` stamps a flick's events). On 2026-11-23, on a 32-thread machine: the 46 browser checks
in 1.8 min (8 one at a time), the 96 harness cases in 2.2 min (about 17). `CEDITOR_TEST_JOBS=1`
runs either one at a time, as before; any other number sets the workers. A worker's port is
5300 + n for the checks and 5400 + n for the harness, so neither touches a dev server on 5173.

**To see CI's runner here, slow the page: `CEDITOR_CPU_THROTTLE=4`.** Every check that boots
through `behaviourKit.mjs` then runs its page's CPU four times slower (Chrome's own throttling,
set after the first load), and the frames come 50 to 150 ms apart as they do on CI. A check that
passes quietly and fails there almost always reads the page on a timer, starts sampling after it
has acted, or gives an animation a fixed window that a slow turn uses up. Make it watch every frame
in the page, wait for its sampler to begin, and sample until a moment the page records. On
2026-12-17 a whole run at 4 failed seven checks of 114; each was fixed, and so were the LCD's SAVE
flash and turn by hand, found the same way. Run only one suite at a time under it: two runAll runs
side by side share the dev-server ports, and each fails the other's checks at boot. The last of
them, sliderShowcase's Together (followers ending at 1 rather than at the leader's 0.9), was a
product bug: a scene following a value by spring was stepped once a frame, and diverged at frames
over about 59 ms. `utils/sceneClock.js` now takes a long frame in steps of 16 ms.

**The checks that drive the editor share one warm dev server a worker** (on 5500 + n, which
`runAll.mjs` starts and hands them as `CE_BEHAVIOUR_URL`). Each of the 59 that boot through
`behaviourKit.mjs` used to start a server of its own and compile the editor afresh, about 20 s
before doing anything (2026-12-10: envelopeShowcase 65 s alone, 44 s on a warm server; all 106
checks 35.7 -> 26.6 min on two workers). A check is
still a process and a browser of its own. `CEDITOR_SHARED_DEV_SERVER=0` gives each its own server
again, for when a failure might be one check leaving something behind on the server.

**`--changed` runs only the checks something they read has changed for**, and CI's browser-checks
job runs that way (`npm run test:browser -- --changed`, here as there). Every pass is kept in
`browser-checks/.state/` (gitignored; CI keeps it in the Actions cache, by branch, a new branch
starting from main's) with a fingerprint of all the check read: what its process read and imported,
what the dev server served it, and, for the checks that drive the editor, which of those it ran code
in. A file a check loaded and never called into counts only by its top level (a `shape:` input), so
an edit inside a renderer's function reruns the checks that drew that control and not the rest. A
check due only a refresh (another browser or Node, a pass over seven days old) runs after the others
as time allows; `--budget-min=N` starts nothing after N minutes and fails the run only for a check
that had to run. A run without `--changed` runs everything and records it all afresh.
`checkDeps.mjs`'s header says what it cannot see; `test/checkDeps.test.js` holds the rules;
`--list` says what would run. It saves most on a focused change: replayed over 60 commits
(2026-12-10), 18 would have run in ten minutes or less, and 42 still needed nearly all 106, since
they changed code every editor check runs (the canvas, the preview surface, the control registry).

`npm run test:everything` runs `test:all`, `test:browser` and `test:component-behavior` one after
the other, each whatever the one before did, and ends on a summary. Every browser check gets its
browser from `browser-checks/chromiumLaunch.mjs`, so `CHROMIUM_PATH` need not be set: on Windows
they find Chrome or Edge themselves, and elsewhere they use `/opt/pw-browsers/chromium`, the link to
whichever Chromium build the container has. (They used to name build 1194's path, and all failed at
launch when the container moved to 1243.) `CHROMIUM_PATH` still overrides both.

`npm run test:component-behavior` runs the component acceptance harness, `componentBehavior.mjs`:
105 cases, each a control edited through the inspector, driven by the pointer and the keys, saved
and reopened. It splits itself into workers (above): about two minutes here, and CI's job of the
same name. Run it when you touch a control's renderer, the inspector or the preview's input
handling; `CEDITOR_BEHAVIOR_CASE="Meter|Crossfader"` runs the cases whose names contain either, in
one process.

### C++ *on* Windows: use a Developer shell, or you will get MinGW

The `native` preset asks for Ninja, and Ninja asks CMake for a compiler, and CMake takes the first
one on `PATH`. `cl.exe` is only on `PATH` inside a Visual Studio Developer shell. So in a plain
PowerShell the configure quietly picks up whatever MinGW happens to be installed, succeeds, and the
mistake surfaces hundreds of lines into the build as `#error "MinGW is not supported."` from
`juce_TargetPlatform.h` — under a pile of consequences (a `(4 == 8)` static assert, an undersized
`CRITICAL_SECTION`, undeclared `memset`/`strlen`/`__cpuid`, a sol2 template error) that all look
like repo bugs and are not.

`CMakeLists.txt` now stops at configure time with that explanation, but the fix is the same either
way. Delete the cache first — it has the compiler pinned:

```powershell
Remove-Item -Recurse -Force build/native
```

then either open **x64 Native Tools Command Prompt for VS 2022** (or run `Launch-VsDevShell.ps1
-Arch amd64`) and configure there, or stay put and name the generator:

```powershell
cmake -S . -B build/native -G "Visual Studio 17 2022" -A x64 -DCEDITOR_SCRIPTING=ON -DCEDITOR_DEV_MODE=OFF
```

### C++ tests, off Windows

```bash
cmake --preset native
cmake --build --preset native-release -- -k 0
ctest --test-dir build/native -C Release --output-on-failure -j 8
```

`CEDITOR_BUILD_APP` defaults to **OFF** on non-Windows, so a bare `--preset native` configures the
test executables and nothing else — no WebView2, no `juceaide`, no plugin bundles. Most of the test
targets are plain executables over `juce_core` with `JUCE_USE_CURL=0` and `JUCE_WEB_BROWSER=0`,
which is why they need no GTK or WebKit development packages. From cold this is roughly six minutes
of build.

`-j 8` runs the test programs side by side, and the run takes as long as its longest test: the
device-profile engine's, about 40 seconds, since it loads the whole profile library (some 400 MB of
JSON) three times. On Windows with the app on, all 46 tests took 45 s that way and 103 s one after
another (2026-11-23), and pass both ways. The same command is the Windows one, in the Developer
shell above. If `DeviceProfileEngine` ever takes minutes again, look for a linear search in the
engine before anything else: one that compared every parameter with every recipe made it 13.

**The `-- -k 0` matters.** Two targets pull JUCE modules that need system development headers:

| Target | Module | Package |
| --- | --- | --- |
| `CEditorDeviceProfileTests` | `juce_audio_devices` | `libasound2-dev` |
| `CEditorPanelParametersTests` | `juce_gui_basics` | `libxrandr-dev` (and the rest of the X11 dev set) |

Without those packages, both fail at the first `#include` — and plain `ninja` stops the whole build
at the first failure, so you get *zero* executables and a `ctest` run where all eleven tests report
`Not Run`. That reads like catastrophe and is nothing of the kind. `-k 0` tells ninja to keep going,
and the other nine targets build and pass.

**Install them and you get eleven of eleven** — there is no permanent gap here, both targets build
and pass on Linux:

```bash
apt-get install -y libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev
```

`CEditorPanelParametersTests` needs that whole X11 set, not just `libxrandr-dev` as the table says.

**Install the packages BEFORE you configure.** This is the trap, and it will cost you an hour.
JUCE resolves `juce_audio_devices`' ALSA dependency through pkg-config *at configure time*
(`linuxPackages: alsa` in the module header, consumed by `JUCEModuleSupport.cmake:640-646`).
Install `libasound2-dev` into a build tree that was already configured without it and CMake will
not notice — it does not re-run because a system package appeared — so the pkgconfig target is
never created, and the target then compiles and fails to *link* with a page of
`undefined reference to 'snd_pcm_open'`. That reads exactly like a missing `target_link_libraries`
in this file, and is not: it is a stale configure. `rm -rf` the build directory and configure again.

If you genuinely cannot install them, exclude the two by name and know what you gave up:

```bash
ctest --test-dir build/native -C Release --output-on-failure -j 8 -E "DeviceProfileEngine|PanelParameters"
```

That leaves the device-profile engine and the panel-parameter model unverified. If your change
touches `CE/src/DeviceProfile/` or panel parameters, that is a real gap — say so rather than
reporting a green run.

### The app runs off Windows

`docs/wine-compile.md` is the standalone version of this section, with the evidence and the
objections answered; it is the page to hand to anyone who says this cannot be done.

The app, player and plugin targets **build, link and run** here. That used to stop at the link,
on `dwmapi`; the library is now linked on Windows only (the calls that use it were already
behind `JUCE_WINDOWS`), and the webview asks for WebView2 by name on Windows only — everywhere
else JUCE's `areOptionsSupported` accepts the platform default alone, so naming it meant the
"runtime unavailable" message and a blank window. JUCE then runs the same UI in WebKitGTK, and
the bridge is JUCE's own `window.__JUCE__` on every backend.

```bash
apt-get install -y wine libgtk-3-dev libwebkit2gtk-4.1-dev libcurl4-openssl-dev \
                   libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev \
                   xvfb scrot xdotool

# juceaide is vendored as a Windows .exe and there is no source to build a native one from.
# It runs under Wine, so wrap it. The wrappers keep the .exe names: JUCEConfig.cmake hardcodes
# that suffix, and nothing requires the file behind it to be a Windows binary.
mkdir -p /tmp/juce-wine && export WINEPREFIX=/tmp/juce-wine/prefix WINEDEBUG=-all
for h in juceaide juce_lv2_helper juce_vst3_helper; do
  printf '#!/bin/sh\nunset TMPDIR\nexport WINEDEBUG=-all WINEPREFIX=/tmp/juce-wine/prefix\nexec wine %s "$@"\n' \
    "$PWD/JUCE/bin/JUCE-8.0.7/$h.exe" > /tmp/juce-wine/$h.exe
  chmod +x /tmp/juce-wine/$h.exe
done

# `unset TMPDIR` is not decoration either: Ubuntu's Wine 9.0 aborts at start ("free(): invalid
# pointer", every run, juceaide's first among them) whenever TMPDIR is set at all, and some shells
# here set it (2026-11-28).

cmake -B build/app -G Ninja -DCMAKE_BUILD_TYPE=Release -DCEDITOR_BUILD_APP=ON \
      -DCEDITOR_SCRIPTING=ON -DCEDITOR_DEV_MODE=OFF -DCEDITOR_SCANNER_WORKER=ON \
      -DCEDITOR_JUCE_HELPER_DIR=/tmp/juce-wine \
      -DCMAKE_CXX_FLAGS="$(pkg-config --cflags gtk+-3.0 webkit2gtk-4.1) -DJUCE_LOAD_CURL_SYMBOLS_LAZILY=1"
cmake --build build/app --target CEditor CEditorPluginScanner
ln -sfn "$PWD/build/app/CEditorPluginScanner" build/app/CEditor_artefacts/Release/   # the app looks beside itself
```

**If the first thing the build prints is `free(): invalid pointer`**, that is Wine and not the
repo. Ubuntu's Wine 9.0 keeps its server's socket under `/run/user/<uid>`, and where that directory
does not exist (a container with no login session; root's is `/run/user/0`) it falls back to a
path it then frees wrongly, so `wine`, `wineserver` and with them `juceaide.exe` abort before
running anything, and the prefix is left holding one file named `wineserver`. `mkdir -p
/run/user/$(id -u) && chmod 700 /run/user/$(id -u)`, delete the half-made prefix, and it runs.
Found on 2026-12-06 with `strace`: the last thing before the abort is `/run/user/0` not being there.

Three things in that configure are not decoration:

- `-DJUCE_LOAD_CURL_SYMBOLS_LAZILY=1` — `juce_core` on Linux references libcurl and the app target
  does not link it. Loading the symbols at run time is JUCE's own answer; the test targets say
  `JUCE_USE_CURL=0` instead.
- `-DCEDITOR_SCANNER_WORKER=ON` — it defaults to the `CEDITOR_BUILD_APP` default, which is OFF off
  Windows, and without the worker beside the binary every scan reports "scanner worker not found".
- `(cd CE/web && npm run build)` first — the app serves `CE/web/dist` from disk (walking up from
  the binary to find it), not from BinaryData.

**Running it.** No display, no audio device: use Xvfb, and tell WebKit not to look for a GPU.
The page takes 60-90 seconds to paint the first time under software rendering; a white window
for a minute is not a failure. A window that stays black long after its log says the page is
shown (the exported player's standalone did, 2026-11-28: "[webview] panel shown" in
`/tmp/ceditor-player-scripts.log` after four seconds, black for minutes) has not been asked to
paint: bare Xvfb has no window manager to expose it. Resize it once, `xdotool windowsize <id> 900
640`, and it paints.

```bash
Xvfb :99 -screen 0 1920x1080x24 &
DISPLAY=:99 WEBKIT_DISABLE_COMPOSITING_MODE=1 WEBKIT_DISABLE_DMABUF_RENDERER=1 LIBGL_ALWAYS_SOFTWARE=1 \
  build/app/CEditor_artefacts/Release/CEditor &
DISPLAY=:99 scrot shot.png          # xdotool drives clicks; File > Hostage… opens the host
```

Data lives in `~/.config/CEditor/instrument-host/`. Seed `scan-paths.json` with
`{"paths":["/dir/containing/vst3s"]}` before the first run and the Instruments column scans it
(the default Windows VST3 roots do not exist here, and `~/.vst3` is not searched). Vendor
`.vstpreset` files are read from `~/Documents/VST3 Presets/<Vendor>/<Plugin>/`.

**What this is and is not.** Off Windows there is no live plug-in worker, and the host process
does **not** load instruments itself: `hostProductBuild.test.js` asserts that the disposable
worker owns the only third-party plug-in constructor, and that guard is the product's word on it.
So a part cannot load an instrument here, and the program-list layer of the library (which needs
a live instance) is Windows-only to exercise. Everything else is the real thing — the
out-of-process scanner, `.vstpreset` scanning, and the child-process auditioner with its crash
isolation: a library of 3,600 Surge XT programs was measured here. On the first pass eighteen
patches crashed the worker, each one named and skipped, the app untouched; once the auditioner
waited for the plug-in to finish loading before playing, none did. (That library was ingested
with a temporary in-process loader that has since been removed for the reason above; the
findings and their tests stand.) Two findings from that run are now fixed and tested: a loaded
plug-in's programs reached the library without the browser being told, and a plug-in that loads
its program on a thread of its own (Surge does) was measured before the sound existed. One lives
in vendored JUCE: the Linux webview bridge framed messages in characters and sent bytes, so any
non-ASCII patch name desynchronised the pipe for good.

**WebKitGTK draws SVG differently, and Chromium cannot show you how.** The browser checks run
Chromium, which is what Windows draws with; Linux draws with WebKit, and on 2026-11-24 the default
knob drew there as squares. These rules came out of it, measured in WebKitGTK 2.52; the first two are
held by `test/shapeClip.test.js` (the reasons are in `editor/SliderShapeFill.svelte`):

- **Inside a `<foreignObject>`, nothing with a layer of its own** — positioned, clipped, translucent,
  transformed. WebKit paints such a layer outside the SVG: past a mask or clip on the foreignObject,
  and over everything the SVG draws after it (the knob's pointer).
- **No `opacity` or `style` on the `<foreignObject>` itself**; put them on a `<g>` around it. WebKit
  fades it through a layer it places without the foreignObject's `x` and `y`, and cuts that much off
  its far side.
- **A filter that HTML uses gives its region in fractions of the box** (`objectBoundingBox`, the
  default), never `filterUnits="userSpaceOnUse"`: WebKit puts a user-space region somewhere other
  than the element, and the element is not drawn at all. Every control a control set gave a shadow
  was blank on Linux until `ShadowFilter.svelte` changed. Held by `test/webkitFilterRegions.test.js`;
  filters on SVG elements inside an SVG are not affected.

A CSS `filter` is a layer too, so a fill's material and shadows go on SVG groups around it instead,
one group per filter: WebKit ignores a list of them on one (`utils/svgFillEffects.js`).

**And a filter is slow there under anything that moves.** WebKitGTK as the app runs it does not
composite: it repaints whatever overlaps what changed, and repaints a filtered element by running
its filter again, whether that element moved or not. So a filter over or under something that
redraws every frame costs the filter every frame: a hammered panel finish under four moving bars,
2 frames a second; three XY pads under their set's bevel, 13. Moving the filter onto a still layer
is not enough (15); drawing its result once into a bitmap is (62). `utils/materialRaster.js` does
that for a finish and a material's light, `components/ShadowCast.svelte` for the shadows of a
control that redraws itself (the XY pad, the Step Sequencer, the wheels, the drum pads, the
crossfader, the chord pad, the arp, the note ribbon, the transport, the matrix, the looper, the macro,
the Turing machine, the recorder, the orbit, the kinetic, the constellation, the timbre pad, the router, the phrase, the setlist, the harmoniser, the splitter, the constraint, the numpad and the panic button: `editor/CanvasControl.svelte`, `castShape`). `meterButtonParts.py` with `joystickMotion.js` notes the frame rates.

To see WebKit draw a fixture page: serve `dist-scenery/`, load it in a WebKit2 4.1 `WebView` from
`/usr/bin/python3.12` with `gi` under `Xvfb` (the three environment variables in "Running it",
above), and grab the window with ImageMagick's `import -window root`.
`browser-checks/webkitgtk/meterButtonParts.py` does that for the editor on the Vite dev server and
runs a scenario in the page (lamps, a legend a letter at a time, Reel, thrown words), clicking with
xdotool; its header has the commands. Given `lcdScreen.js` as a third argument it runs the LCD's
Screen effects instead (power, the backlight, a change, a page), on a wider screen; given
`keyboardKeys.js`, the Keyboard's keys (travel, light, the sweep, names thrown); given
`pixelScreen.js`, the Pixel Display's Screen effects (power, a message, change, pages, phosphor); given
`envelopeMotion.js`, the Envelope's motion (drawn on, points in, words thrown, the sweep, a ring under the
pointer); given `joystickMotion.js`, the XY pad's (drawn on, a ripple through a mask, a glow, the puck
stretched and settling, trails, the corners, the readouts, the demos), pressing and releasing with
xdotool, and the frame rate of each panel; given `stepSequencerMotion.js`, the Step Sequencer's (rings,
a line, cells popped on the sets' shaped cells, rings spreading, notes thrown, a step clicked and a run
painted by a real hand), and its panels' frame rates; given `wheelMotion.js`, the pitch and mod
wheels' (a lift by a real hand, ridges, the light, rail, lamp and LEDs beside the wheel, an arc, a value
thrown), and their frame rates; given `drumPadMotion.js`, the Drum Pads' (flashes over a pad, rings,
a press, heat, a choked pad pinched out, a roll held by a real hand, names thrown, the header ticker
inside its clip), and their frame rates; given `crossfaderMotion.js`, the Crossfader's (a lift by a real
hand, the trail, the lights at the groove's ends, the wash, the readout, a side's name thrown), and
their frame rates; given `chordArpMotion.js`, the Chord Pad's and the Arp's (a progression and a walk by
their Demos, a chord taken by a real hand, a bloom, keys in turn, the needle, the voice lines, a ring
sliding, a pop, words thrown), and their frame rates; given `noteRibbonMotion.js`, the Note Ribbon's
(a finger by its Demo, a zone played by a real hand, the zone lit under the touch, a trail, rings, the
bubble growing, names thrown, the pitch with its cents), and their frame rates; given
`transportMotion.js`, the Transport's (a Demo clock that never starts the real one, Play pressed by a real
hand, the flash, the lamps, the needle, the readout rolling inside its clip, the line, the tempo's
pulse), and their frame rates; given `matrixMotion.js`, the Matrix's (pulses along the routes, glows on
their cells, the sources' lamps, the sums, a halo and a value thrown by the Patch demo's hand, a flash set
by the panel's script, a cell taken by a real hand), and their frame rates; given `looperMotion.js`, the
Looper's (laps flashing, a wash behind the playhead, the part played lit, glows about the beads, the
numbers, sparks, levels, a rim, a pen and a take swapped by the Demo's hand, a take recorded by a real
hand), and their frame rates; given `macroMotion.js`, the Macro's (the set's knob turned by the Demo, a
glow and ticks round the ring, a trail, values thrown, light along the lanes, the reach, the curves,
wires, a flash at an end, chevrons, a knob turned by a real hand), and their frame rates; given
`turingMotion.js`, the Turing machine's (a glow round the step playing, flashes, a trail, values thrown,
ghosts, the lock, the seam, the gate's light, threshold and ring, the bars painted by a real hand), and
their frame rates; given `recorderMotion.js`, the Recorder's (notes outlined as they sound, the
playhead's glow, names thrown, a row lit, the rim, the ink tip, veils, the count-in, stalks, the
contour, a recorder armed by a real hand), and their frame rates; given `orbitMotion.js`, the Orbit's
(arcs on the rings, laps, edge ticks, meters, shadows, the scope, sparks, an orbit taken by a real
hand), and their frame rates; given `kineticMotion.js`, the Kinetic's (a ball squashed about its own
centre, ghosts, a wall flashing, rings, the crosshair, the meter, a box taken by a real hand), and their
frame rates; given `constellationMotion.js`, the Constellation's (the probe's path, ripples, lines ending
on the stars, twinkles on their stars, a name thrown, bars along the foot, light along the links, the
Tour's hand, a map taken by a real hand), and their frame rates; given `timbreMotion.js`, the Timbre's
(the puck's path, ripples, the tint under it, the crosshair, lines ending on the anchors, swells on them,
a name thrown, bars along the top, the ring round the puck, the Visit's hand, a pad taken by a real hand),
and their frame rates; given `routerMotion.js`, the Router's (the history across the input bar, the lamp,
the value, the trace and the light inside the translated curve, node rings, wires ending on the lanes,
peak ticks, glows, the Sweep's hand, a curve node taken by a real hand), and their frame rates; given
`phraseMotion.js`, the Phrase's (a column outlined round its cells, flashes over notes, names above their
cells, the contour through cell centres, the gutter lit, a bar line in its gap, velocities inside their
cells, the Compose hand, a cell painted by a real hand), and their frame rates; given `setlistMotion.js`,
the Setlist's (a highlight sliding between rows, a flash over a row, a name over the list, the lamp, the
up-next outline, the progress, a beat in a row, the pedal, a hand on a row, a row clicked by a real
hand), and their frame rates; given `harmoniserMotion.js`, the Harmoniser's (blooms covering their keys,
arcs over the keyboard, a name over it, intervals and names inside their keys, glows round them, a
released key fading, the Melody hand, a key pressed by a real hand), and their frame rates; given
`splitZoneMotion.js`, the Split Zone's (lines from keys into bands, flashes over bands, words above them,
landing rings, the split at a band's edge, tints over the keys, counts in the bands, the hands on a key
and on the split, a key pressed by a real hand), and their frame rates; given `constraintMotion.js`, the
Constraint's (arrows over bars, the stack along the foot, light between bar tops, the badge, ghosts a
bar wide, a glow round a bar, deltas over bars, the hand on a bar, a bar dragged by a real hand), and
their frame rates; given `numpadMotion.js`, the Numpad's (flashes over keys, rings round them, digits in
flight, the cursor, the commit flash, the roll's nested clip, the range, the hand on a key, a key pressed
by a real hand), and their frame rates; given `panicMotion.js`, the Panic's (the hazard border's dashes
running inside the face, the beacon round it, ticks along its top, the shockwave, "sent" in the corner,
the Drill's hand, a real press), and their frame rates; given `stripMotion.js`, the touch strip's (rings,
a trail, a glow and the Tap's finger on the strip's middle line, the bend light, rail and LEDs, a value
thrown, a strip touched by a real hand), and their frame rates; given `labelMotion.js`, the Label's (an
underline under the words and as wide, a marker over them, a caret after the last letter, a marquee's
words scrolled inside it, swaps, the Demo's words), and their frame rates; given `comboboxMotion.js`, the
Combobox's (the arrow turned while a list opened by a real hand is open, the list dropping open under the
box, the highlight block landing on the row under the pointer, the flash, the dots and the count, the
Demo's choices), and their frame rates; given `listboxMotion.js`, the Listbox's (the indicator landing on
the pick, the flash and the pulse over it, the highlight kept in view as the list glides or jumps, a slid
row and a grown one, the cascade, the Demo's picks), and their frame rates; given `textInputMotion.js`, the
Text input's (the ring just outside the field and the name above it, neither clipped by the box, the line
along its foot, a real click taking the keys, the key flash, the count, the Demo's words in the native
field), and their frame rates; given `spinnerMotion.js`, the Number's and the Range's (the flash on the − or
+ the value went by, the change thrown from the field's middle, the field flash, the old number, the edge
glow on the side it went, the bar inside the box, the Demo's numbers in the native fields), and their frame
rates; given `progressMotion.js`, the Progress bar's (the stripes' layer as long as the fill, the flash over
the row, a mark at each quarter, the percentage at the fill's end and centred on the row), and their frame
rates; given `shapeMotion.js`, the Shape's (the outline drawn on, the trace along it, the shape turning and
its rings growing about its own centre, the Morph's kinds), and their frame rates; given `tabContainerMotion.js`, the Tab container's (the bar on the tab
showing at the strip's foot, the flash over the new tab, the page's children coming in along the strip
inside its clip, the fade, the name over the page, a tab clicked by a real hand), and their frame rates; given
`scrollAreaMotion.js`, the Scroll area's (the rows drawn where the content is, the glide, the fade as
`-webkit-mask-image` on the clip, the light over the thumb, the chevron at the foot, a real wheel notch
taking the Demo over: `CMD:{"scroll":"down"}`), and their frame rates; given `imageMotion.js`, the
Image's (its copy of the picture with the box's own gone under it, the drift inside the box's clip, the
develop's filter and the wipe's clip-path on HTML, the box tilting toward a pointer moved by xdotool, the
Demo's hand), and their frame rates; given `frameMotion.js`,
the Group's and the Container's (the light on the border, the brackets in the corners, what it holds
arriving, the frame lit by a press through xdotool, the Spotlight's ring on each control), and their frame
rates; given `menuBarMotion.js`, the Menu Bar's (the line under the title lit, inside its sides and gliding
between them, the flash and the ring over a title the Tour lit, a real pointer taking the Tour over, a real
click opening a menu), and their frame rates; given `curveMotion.js`, the Curve Display's (the curve let out through its clip, the stop band, cutoff line and peak where the dot is, a band's bell, gain thrown and flat tick, a waveform scrolled and scanned, a dot grown, rippled, guided and read by a real hand, a Demo taken over), and their frame rates: written on Windows on 2026-12-14 and not yet run. A fourth thing it learned: WebKit measures a nested `<svg>` with
`getBoundingClientRect` by what it holds, not by the viewport that clips it, so a check of a clip reads
the nested svg's own `x`, `y`, `width` and `height`. Two things it learned: an `import()` in a WebKit user script
resolves against the user script, not the page, so the loader goes in through a `<script>` element;
and a title is cut at about a thousand characters, so a report is read back with
`evaluate_javascript`, not sent in the title. A third: restart the dev server after editing a
component it has served. Its hot updates leave the app on timestamped copies of the stores, and the
scenario's loader imports the plain ones, so `addPanel` adds to a store nothing draws: "No document
open", and every check fails with nothing found (2026-11-29).

Note that the eleven C++ test targets, the Windows-only `#if JUCE_WINDOWS` branches and MSVC's
opinion of the source are still what they were: a green run here is not a Windows run.

**Validating the plug-in.** The same configure builds the player plug-in in every format; point it
at a panel and run the hosts' conformance suites over the result
([docs/plugin-validation.md](docs/plugin-validation.md) says where to get them):

```bash
node tools/scripts/prepare-export-panel.mjs "CE/panels/Roland GAIA SH-01.cepanel" /tmp/gaia-export.cepanel
cmake build/app -DCE_VST_PANEL_PATH=/tmp/gaia-export.cepanel "-DCE_VST_PRODUCT_NAME=GAIA Validate"
cmake --build build/app --target CEditorPlayerVST_VST3 CEditorPlayerVST_CLAP CEditorPlayerVST_LV2
node tools/scripts/validate-plugins.mjs build/app/CEditorPlayerVST_artefacts/Release/{VST3,CLAP,LV2}/GAIA\ Validate.*
```

The LV2 target needs a display to *build*: its last step runs `juce_lv2_helper`, which loads the
plug-in to write its `.ttl` files, and with no `DISPLAY` that stops the build on `Gtk-WARNING:
cannot open display` after 189 of 190 steps. Start Xvfb first and export `DISPLAY` for the build
as well as for the validators.

**Never point `CE_VST_PANEL_PATH` at a saved `.cepanel`.** A saved file stores each control as a
difference from its type's defaults, and each entry of its lists (bindings, grab areas, channels,
choices) as a difference from a baseline, and carries neither, so the plug-in has nothing to
rebuild them from and every default-valued property is missing. The first validation runs did
exactly that, and the player log filled with 14,000 refused script writes that were an artefact of
the setup, not of the panel. `prepare-export-panel.mjs` writes the export payload the app would:
the same two differences, baked, carrying what they are against (`controlDefaults`: the type
defaults, and the baselines under `entries`), from which the plug-in rebuilds each control. The
exporters do this themselves.

Do this when you touch `CE/src/Player/`, the CLAP wrapper or the plug-in's CMake. Its first run
found five defects that no other test here could see. Linux is also where the host-thread
problems show: an LV2 there has a message thread of its own inside the plug-in.

For a single file, `-fsyntax-only` is faster than standing the whole thing up, and catches the same
class of mistake:

```bash
g++ -fsyntax-only -std=gnu++23 -I CE/src -I JUCE/include/JUCE-8.0.7/modules \
    -I /usr/include/freetype2 -I /usr/include/libpng16 \
    -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_WEB_BROWSER=1 -DJUCE_USE_CURL=0 \
    -DJUCE_STANDALONE_APPLICATION=1 -DLINUX=1 -DNDEBUG=1 \
    $(for m in core audio_basics audio_devices midi_ci data_structures events graphics \
               gui_basics gui_extra; do printf -- '-DJUCE_MODULE_AVAILABLE_juce_%s=1 ' $m; done) \
    CE/src/ValueTreeBridgeHandlers.cpp
```

Two things this does **not** cover, and you should say so rather than claim a clean build:
`#if JUCE_WINDOWS` branches are not compiled, and GCC is not MSVC.

---

### Matching CI's configure

CI configures with `-DCEDITOR_SCRIPTING=ON -DCEDITOR_DEV_MODE=OFF`. Match that when your change
touches `CE/src/Scripting/` or the player's script integration — otherwise the scripting,
Python-engine and player-script tests are not configured at all and a green local `ctest` proves
less than it appears to. The first configure with scripting on needs network: FetchContent pulls
Lua and sol2.

### Node-side toolchain checks (fast, no build)

```bash
node tools/scripts/nativeHandlers/verify-all.mjs
node tools/toolchains/languages.mjs status
```

`verify-all.mjs` builds and runs real C++, Java and C# handler modules where it finds a compiler,
a JDK with `jlink` and `dotnet`, and skips each check it cannot run. CI runs it on Windows with
`--require`, where a skip fails; pass the same flag locally when you touch
`tools/scripts/nativeHandlers/` or the loader, so a missing toolchain does not read as a pass.

### Device profiles

The profiles in `CE/profiles/test/` are generated; never edit one by hand. The rules and the
commands are in `tools/profiles/README.md`. Before pushing a change to a profile or its tools:

```bash
node tools/profiles/roland/make-profiles.mjs --check && node tools/profiles/roland/make-cc-profiles.mjs --check
node tools/profiles/sequential/make-profiles.mjs --check
node tools/profiles/korg/make-profiles.mjs --check
node tools/profiles/novation/make-profiles.mjs --check
node tools/profiles/moog/make-profiles.mjs --check
node tools/profiles/yamaha/make-profiles.mjs --check
node tools/profiles/waldorf/make-profiles.mjs --check
node tools/profiles/elektron/make-profiles.mjs --check
node tools/profiles/behringer/make-profiles.mjs --check
node tools/profiles/arturia/make-profiles.mjs --check
node tools/profiles/asm/make-profiles.mjs --check
node tools/profiles/nord/make-profiles.mjs --check
node tools/profiles/modal/make-profiles.mjs --check
node tools/profiles/dreadbox/make-profiles.mjs --check
node tools/profiles/udo/make-profiles.mjs --check
node tools/profiles/groove/make-profiles.mjs --check
node tools/profiles/teenage/make-profiles.mjs --check
node tools/profiles/sonicware/make-profiles.mjs --check
node tools/profiles/blackcorp/make-profiles.mjs --check
node tools/profiles/erica/make-profiles.mjs --check
node tools/profiles/expressive/make-profiles.mjs --check
node tools/profiles/alesis/make-profiles.mjs --check
node tools/profiles/gamechanger/make-profiles.mjs --check
node tools/profiles/hammond/make-profiles.mjs --check
node tools/profiles/tastychips/make-profiles.mjs --check
node tools/profiles/jomox/make-profiles.mjs --check
node tools/profiles/twisted/make-profiles.mjs --check
node tools/profiles/dexibell/make-profiles.mjs --check
node tools/profiles/vermona/make-profiles.mjs --check
node tools/profiles/modor/make-profiles.mjs --check
node tools/profiles/gotharman/make-profiles.mjs --check
node tools/profiles/radikal/make-profiles.mjs --check
node tools/profiles/kodamo/make-profiles.mjs --check
node tools/profiles/shorepine/make-profiles.mjs --check
node tools/profiles/catalogue.mjs --check     # docs/device-profile-library.md; if stale, also `npm run docs:help`
node CE/dpd/tools/from-legacy.mjs --check     # every profile converts to the DPD model the Designer opens, and emits back
```

and build `CEditorDeviceProfileTests` **in Release** (`cmake --build build/native --config Release
--target CEditorDeviceProfileTests`): `ctest -C Release` runs the Release binary, and a Debug-only
build leaves it stale, so a new profile is silently not run. The C++ engine refuses an out-of-range
value the JavaScript one accepts, which is how the first CC profiles' broken vector was caught.

`docs/verify-end-to-end.md` is the full gated checklist for the export toolchain, most of which is
Windows-only. Gates 0 and 1 run anywhere and are the cheapest way to catch a broken script/export
path.

---

## Git etiquette

- Work on the branch you were given. Create it locally if it does not exist.
- Commit messages describe what changed and why, in the repo's existing voice: a short title
  line, then prose that explains the problem before the fix. Read `git log` before writing one.
  Keep the `Co-authored-by: Claude <noreply@anthropic.com>` trailer the history already uses;
  do not put a model version in a commit, a PR body or a code comment.
- Push with `git push -u origin <branch>`. Retry only on network failure.
- Do not open a pull request unless asked for one.

---

## Repo orientation

`README.md` has the architecture and project layout; `docs/README.md` indexes the rest. The short
version: Svelte for all UI, JUCE 8 for the non-visual backend, WebView2 bridging the two, and panel
scripting in seven languages over one shared API.

```
CE/src/      C++ backend (JUCE) — bridge, DeviceProfile, Player, Scripting, Export
CE/web/      Svelte frontend — CE_Application (editor), CE_Panel (renderers), Player
CE/tests/    C++ test sources; targets and add_test() live in the root CMakeLists.txt
tools/       Export, packaging, toolchain provisioning and QA scripts
docs/        User-facing docs; docs/design/ holds the design records
```

`CMakeLists.txt` is heavily commented and those comments are load-bearing history — several of them
record a trap somebody already fell into (the vendored `JUCE/bin` helpers versus the blanket `*.exe`
ignore rule, the `CEDITOR_BUILD_APP` guard that used to refuse to configure anywhere but Windows).
Read the comment before changing the thing it sits above.
