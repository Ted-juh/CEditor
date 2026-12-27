# Verifying the export toolchain end-to-end

A gated checklist: each gate has an **action**, the **expected result**, and **what it proves**. Run
top-to-bottom; if a gate fails, capture the noted output before moving on. Two tracks:

- **Track A — from a source checkout** (your `C:\dev\projects\conspire`): verifies the new in-app
  features *and* a real test-panel compile, because the build environment is present.
- **Track B — from the installer**: verifies `build-conspire.cmd` → install → launch → toolchain management.
  (Compiler-free VST3 export uses the installed template; extra runtimes need a build environment — see
  `docs/scripting-language-options-and-shippable-export.md` §3a.)

---

## Gate 0 — Sync + prerequisites (1 min)

```powershell
git pull
node --version          # Node.js on PATH (the app shells it for export + provisioning)
```
Visual Studio (Desktop C++) **or** the bundled LLVM-MinGW is needed to compile a plugin. If you have VS,
nothing else is required for C++; C#/Java/Python toolchains are fetched on demand.

**Proves:** you're on the latest branch and Node is reachable.

---

## Gate 1 — Node engine (fast, no build) (1 min)

```powershell
node tools\scripts\nativeHandlers\verify-all.mjs
node tools\toolchains\languages.mjs status
node tools\toolchains\languages.mjs preflight tools\scripts\nativeHandlers\selftest.conspire
```
**Expected:** `verify-all` reports each language check ✓ (or "skipped" where a toolchain is absent — not a
failure). `status` prints a JSON list of languages with `installed` true/false + sizes. `preflight` lists
the selftest's 7 languages and which toolchains are missing.

**Proves:** the provisioning engine + language map + the native-handler generators are intact before any
heavy build. **If this fails, stop here** — fix the node side first (cheapest to debug).

---

## Track A — source checkout

### Gate A1 — Rebuild the app (C++ changes) (2–5 min)

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\build-native.ps1 -Configuration Debug
```
**Expected:** compiles with no errors. This includes the new bridge handlers
(`toolchainStatus`/`provisionToolchains`/`removeToolchains`, `conspireSourceRoot()`).

**Proves:** the Settings-panel backend + the install-dir exporter resolution compile.
**If it fails:** capture the compiler error (file:line) — it's in `ValueTreeBridgeHandlers.cpp` /
`ValueTreeBridge.h`.

### Gate A2 — Launch + open the Scripting Toolchains panel

```powershell
# Terminal 1
cd CE\web ; npm run dev
# Terminal 2
.\build\native\CONspire_artefacts\Debug\CONspire.exe
```
In the app: **Settings → Scripting Toolchains**.

**Expected:** Lua/JavaScript/TypeScript = "Built in"; Python/C++/C#/Java show "Installed" or
"Not installed (+size)" matching Gate 1's `status`. Click **Install** on a not-installed language → a
progress log streams and it flips to "Installed". Click **Remove** → it flips back (shared C++ toolchain
is never removed).

**Proves:** Step 2 (in-app toolchain management) end-to-end through the C++ bridge.

### Gate A3 — Compile the test panel *from the program*

In the app: **File → Open** → `tools\scripts\nativeHandlers\selftest.conspire`, then click **Build /
Export VST3**. Watch the build console.

**Expected, in order:**
- `Native handlers: ... panel uses [cpp, csharp, java]`
- If a toolchain is missing: `Toolchains: panel needs [...]; installing missing: ... (one-time)...`
  then download progress (first run only).
- `Web bundle: up-to-date ... skipping Vite build.` **or** `Building web bundle...` (first run / after a
  UI change). Re-export immediately → second time it should say **skipping**.
- `✓ cpp: +~0.5 MB`, `✓ csharp: +~22 MB`, `✓ java: +~31 MB`, Python `+~56 MB`.
- `EXPORTED: ...\export-out\SelfTest.vst3` and `buildComplete` ok.

**Proves:** Steps 1 (on-demand provisioning), 3 (Vite-skip on re-export), and in-app export of all seven
languages. **If a language is skipped:** the console prints the exact reason (missing toolchain / build
error) — capture that line.

### Gate A4 — Load in the DAW

```powershell
xcopy /E /I /Y export-out\SelfTest.vst3 "C:\Program Files\Common Files\VST3\SelfTest.vst3"
```
In Reaper: add the **SelfTest** VST3 to a track, route its MIDI out to a MIDI monitor/recorder, open the
plugin window.

**Expected:** CC **20–26** all fire on window-open: lua=20, js=21, ts=22, python=23, cpp=24, csharp=25,
java=26. Put the plugin on a **second track** too → CC 25/26 fire there as well (the multi-instance fix).

**Proves:** the shipped plugin actually runs every language, incl. C#/Java on multiple instances.

---

## Track B — installer

### Gate B1 — Build the installer (5–10 min)

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-installer.ps1
```
**Expected:** builds the frontend + native app (DEV_MODE OFF), stages to `build\package\stage\CONspire`
(including `tools\` — verify `build\package\stage\CONspire\tools\toolchains\languages.mjs` exists and that
`tools\toolchains\` has **no** `llvm-mingw/dotnet/jdk` binary subdirs), and compiles
`build\package\installer\CONspire-Setup-0.2.0.exe` (needs Inno Setup 6; otherwise it stops at "staged").

**Proves:** Step 4 staging (the export pipeline + toolchain scripts are in the install tree; binaries are
not bundled).

### Gate B2 — Install with a language selection

Run `CONspire-Setup-0.2.0.exe`. On **Select Components**, choose **Custom** and tick e.g. **C#** only (or
**Full**).

**Expected:** install completes; you'll see "Installing .NET scripting toolchain…" during install (the
installer runs the **bundled** Node, so this works with no system Node; best-effort — if a download fails
it's fetched on demand later). Installed tree under `%ProgramFiles%\CONspire` contains `CONspire.exe`,
`web\dist\`, and `tools\` (including `tools\node\node.exe`).

**Proves:** the installer language-component page provisions the chosen toolchain.

### Gate B3 — Installed app: toolchain management

Launch the installed CONspire → **Settings → Scripting Toolchains**.

**Expected:** the languages you ticked show "Installed"; others "Not installed" with working Install
buttons. Install/Remove work for a **standard (non-elevated)** user because runtime provisioning writes to
`%LOCALAPPDATA%\Modus Operandi\CONspire\toolchains` (the per-user dir set via `CONSPIRE_TOOLCHAIN_DIR`), not Program Files.
(Same panel as A2, now from the install dir — proving `conspireSourceRoot()` finds `tools\` beside the exe
and the bundled `tools\node\node.exe` runs.)

**Proves:** the installed app manages toolchains.

### Gate B4 — Export away from the source checkout

Launch the staged/installed app as a standard user, with no source checkout required. Create a
panel using Lua or JavaScript, select VST3 only and export. Verify the output under
Documents → CONspire → Exports, then scan/load it in a host and exercise its controls and scripts.
Export a second panel and verify distinct plugin identities. Confirm the shipped Node and
`tools/scripts/shared` identity helpers are used, and the app loads `web/dist` without localhost.

CLAP/LV2 templates and C++/C#/Java/Python template runtimes are currently unsupported. Reopen an
older panel with CLAP/LV2 selected: it must export VST3, explain the skipped formats in the log and
preserve its saved format settings. Unsupported runtimes must explain the refusal and preserve
a previous export. Test those supported combinations with the compiling exporter in Track A.
A standalone per-panel export is not implemented.

---

## Gate S — the Sound Browser against a real VST3 (20 min, any OS)

Everything else in the host's suite proves the browser against `StubSynthProcessor`, which is a
DC generator with three parameters. It is the right tool for routing, identity and refusals and
it cannot answer the question the auditioner exists to answer: **do the measurements describe
the sound, or the probe?** This gate answers it, and it has already earned its keep — it found a
bug in which every preset was measured with the *previous* preset's sound, one whole render
behind, with every number plausible.

Needs no Windows and no purchased plug-in: the instrument is in the repo.

```bash
# 1. Build the verification instrument (a real VST3).
cd tools/verification/probe-synth
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$PWD/../../../JUCE/lib/cmake/JUCE-8.0.7"
cmake --build build

# 2. Build the gate and the out-of-process scanner.
cd ../../..
cmake -B build/real -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DHOSTAGE_SCANNER_WORKER=ON -DHOSTAGE_REAL_PLUGIN_CHECK=ON
cmake --build build/real --target HoSTageRealPluginCheck HoSTagePluginScanner

# 3. Run it. On a headless Linux box, wrap it: xvfb-run -a …
./build/real/HoSTageRealPluginCheck \
    "tools/verification/probe-synth/build/ProbeSynth_artefacts/Release/VST3/Probe Synth.vst3" \
    ./build/real/HoSTagePluginScanner
```

Expect `ALL PASSED`, and read the three measured lines it prints even when it passes — they are
the actual numbers, and a change that makes them implausible while keeping the orderings true is
exactly what this cannot catch on its own.

It measures the library **twice**: once through the out-of-process auditioner (Stage B2, the
default) and once in this process, and requires the two to agree. A browser whose numbers depend
on where they were taken cannot compare a preset measured last year with one measured today, so
that agreement is the thing the change rests on — and it is also the only check anywhere that
the in-process fallback, which a build shipping no worker uses, still works.

**It works with any instrument**, and that is worth doing occasionally with something large and
real: point it at a commercial synth and it will scan, load, measure every program, snapshot
them, rank them and diff two saves. With a plug-in that is not `probe-synth` it skips the
assertions about *which* program should measure brighter — it cannot know — and prints what it
measured for reading by hand instead.

What a *crashing* or *hanging* plug-in does to the auditioner is not this gate's question — it
cannot make a real plug-in die on demand. That is `SonicAnalysisWorkerTests`, which drives the
same coordinator against the stub worker and is in CI.

Two things it needs that the stub tests do not, both documented on `InstrumentHostService::Options`:
the analysis executor must be a **real background thread** (the job borrows an instance through
the asynchronous instantiate hook and waits for it, so running inline on the thread that would
deliver it is a deadlock), and `onControlThread` must be **wired to the message thread** (applying
a preset to a VST3 is a controller operation that JUCE marshals; doing it on the job's own thread
and rendering immediately measures the state that was there before).

## Quick triage

| Symptom | Where to look |
|---|---|
| `verify-all` fails | the named sub-check under `tools/scripts/nativeHandlers/**` |
| App won't build | `ValueTreeBridgeHandlers.cpp` / `ValueTreeBridge.h` compiler error |
| Toolchain panel empty | Node missing (bundled `tools\node\node.exe` absent + none on PATH → panel shows a "Node not found" note), or `tools\toolchains\languages.mjs` missing from the run dir |
| A language skipped at export | the `⚠ <lang>: NOT built — <reason>` console line |
| Re-export still rebuilds Vite | a `CE/web/src` file changed (expected); else check `forceWebBuild` |
| CC 25/26 missing in DAW | the export console's csharp/java lines; multi-instance → confirm the build is post-`650530f` |
