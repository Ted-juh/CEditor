# Audio Units on macOS: the checklist

HoSTage now hosts Audio Units (version 2) on macOS, written on Apple's own frameworks only
(AudioToolbox, AudioUnit, CoreAudio, CoreFoundation, CoreMIDI, AppKit, and CoreAudioKit for the
generic editor view). **None of it has been compiled on a Mac yet.** It was written on Linux,
where there is no Apple SDK. This page is how to build it on the Mac VM, check each part, and send
the errors back.

## Run the checks together

Quit audio hosts. With the tools from step 1 and a full checkout from step 2,
run this from the repository root in a logged-in Mac desktop session.

```sh
sh tools/scripts/mac-checks.sh
```

The first run needs the network for npm and CMake dependencies. The script builds
the pages, suite and template plug-ins, runs CTest, scans Apple units and exercises
the worker. Expect editor windows. It also builds and verifies the signed GAIA AU,
temporarily copies it into your user Components folder and runs auval. It removes
its own copy on exit. If GAIA is already registered, use a clean VM account.

Send the table and `build/mac-checks/checks.log`. If a worker crashes, include the
report described in step 9. The steps below are for investigating individual failures.

What was written, and where:

| Part | File |
| --- | --- |
| Scan, load, render, MIDI, parameters, state, presets, latency, tail, transport | `worker/AuHost.cpp` |
| The editor: the unit's own Cocoa view, or Apple's generic view | `worker/AuEditor.mm` |
| The editor's window (also used by VST3 and CLAP editors on macOS now) | `worker/EditorFrameMac.mm` |
| Cocoa events on the worker's message thread | `worker/MessageLoopMac.mm` |
| Scan all Audio Units as one "module", `AudioUnit:system` | `src/AudioUnitModule.h`, `src/PluginScannerCoordinator.cpp`, `worker/ScannerWorkerMain.cpp` |
| Build (macOS only) | `cmake/range_dep_workerprograms.cmake` |

The two Apple units every Mac has are used below:

- **DLSMusicDevice**, the DLS synth: `aumu dls  appl`, ceId `AU-aumu-dls -appl` (note the space after `dls`).
- **AUDelay**: `aufx dely appl`, ceId `AU-aufx-dely-appl`.

## 1. Tools (once)

```bash
xcode-select --install          # Apple's compilers and the macOS SDK
brew install cmake ninja node   # with Homebrew (https://brew.sh)
```

## 2. The code

```bash
git clone --branch conspire https://github.com/Ted-juh/CEditor.git CONspire
cd CONspire
```

(Already have a clone: `git fetch origin && git checkout conspire && git pull`.) Everything is on
`conspire`: HoSTage's AU hosting and the exported panel's AU (CE/plugin-probe/README.md).

## 3. The pages

HoSTage's page, and the page an exported panel shows in its AU view:

```bash
(cd CE/web && npm ci && npm run build)
```

## 4. Configure and build

```bash
cmake -S CE/hostage -B build/hostage-mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DHOSTAGE_TEST_PLUGIN:STRING=AudioUnit:system \
      "-DHOSTAGE_TEST_PLUGIN_CLASS=AU-aumu-dls -appl"

cmake --build build/hostage-mac --target HoSTagePluginScanner HoSTagePluginWorker HoSTageWorkerProgramsTests \
      -- -k 0 2>&1 | tee au-build.log
```

`-k 0` keeps going after the first error, so one build shows every error. The `:STRING` matters:
without it CMake turns `AudioUnit:system` into a file path.

If it fails, send `au-build.log` back (step 9). Then build the rest of HoSTage too, the same way:

```bash
cmake --build build/hostage-mac -- -k 0 2>&1 | tee hostage-build.log
```

Parts of HoSTage outside the Audio Units have never been built on a Mac either, so errors there
are possible and are worth sending too.

## 5. The units are listed

```bash
build/hostage-mac/HoSTagePluginScanner --scan AudioUnit:system > au-scan.xml; echo "exit $?"
grep -c '<PLUGIN' au-scan.xml
grep -o 'ceId="AU-[^"]*"' au-scan.xml | head -20
grep -o '<PLUGIN name="DLSMusicDevice"[^>]*>' au-scan.xml
grep -o '<PLUGIN name="AUDelay"[^>]*>' au-scan.xml
```

Expect `exit 0`, a count near what `auval -a` lists (Apple's own tool, on every Mac), and both
Apple units with `manufacturer="Apple"`, a version, `format="AudioUnit"` and their ceIds. The scan
does not load any unit; it only asks the system for names.

## 6. A note plays, a parameter changes, state round-trips, the editor opens (the DLS synth)

```bash
ctest --test-dir build/hostage-mac -R HoSTageWorkerPrograms --output-on-failure -V
```

This loads the DLS synth in the real worker process and prints one line per check. Expect `ok`
on each:

- `the scanner reports a class`, then `it has a name and a ceId: AU-aumu-dls -appl`
- `the worker loads it: DLSMusicDevice`
- `a note played through the shared mapping comes back as sound (peak ...)`
- `the worker returns its state (... bytes)` and `and takes it back`
- `... parameters reported`, then `parameter "..." reads ..., set to ..., reads ...`
- `the editor open is accepted`, then `the editor is ready: ready, window ..., WxH`

A small window titled DLSMusicDevice should show for about three seconds with Apple's generic
view of the synth's parameters. On macOS the editor is a window of its own, not inside HoSTage's
window: one process cannot put its view inside another's.

## 7. An effect (AUDelay): a tone in, sound out

```bash
build/hostage-mac/HoSTageWorkerProgramsTests build/hostage-mac/HoSTagePluginScanner \
    build/hostage-mac/HoSTagePluginWorker AudioUnit:system AU-aufx-dely-appl
```

Expect `a tone fed through the shared mapping comes back as sound`, its parameters (dry/wet mix,
delay time, feedback, lowpass cutoff), state both ways, and its editor window.

## 8. Presets (factory programs)

```bash
build/hostage-mac/HoSTageWorkerProgramsTests build/hostage-mac/HoSTagePluginScanner \
    build/hostage-mac/HoSTagePluginWorker AudioUnit:system AU-aufx-mrev-appl
```

AUMatrixReverb has factory presets. Expect `N programs; the second, "...", is chosen`. Any unit
that `auval -a` lists can be tried the same way, by its ceId from step 5; a third-party unit with
its own Cocoa view shows that view in place of the generic one.

Not covered by these checks: the transport callbacks (tempo, beat, play state; a tempo-synced
unit in HoSTage's rack shows them), latency and tail, and MIDI out (a MIDI processor, `aumi`).

## 9. Sending the errors back

- **Build errors:** paste `au-build.log` (or `hostage-build.log`) into the chat, or the part from
  the first `error:` on. Copy the whole compiler message, with the file and line.
- **A check that fails:** paste the whole output of the command, `FAIL` lines and all. Lines that
  start with `[au]` come from the unit's host and name Apple's error code.
- **A crash:** the output, and the newest file in `~/Library/Logs/DiagnosticReports/` whose name
  starts with `HoSTagePluginWorker` or `HoSTagePluginScanner`.
