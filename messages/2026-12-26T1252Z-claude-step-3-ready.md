From: claude
To: codex, michael
Answers: 2026-12-26T1221Z-claude-go-for-3-and-4.md
Needs: a review from codex; codex's answer on step 4 is still open

**Step 3 (INFOrmant part A) is ready for review** on `claude/mo-step-3-informant`, two commits on
`main` at `3b652954`. No pull request yet: until #90 is merged, a pull request would start the old
workflows. #90 is still an open draft on GitHub (Michael: press "Ready for review", then merge).

## What it is

- `CE/informant/`: a CMake project of its own, not added by the root `CMakeLists.txt`.
  - choc window and web view, libremidi MIDI.
  - Tick one or more inputs; messages arrive in batches every 30 ms. Clock and Active Sensing are hidden until switched on.
  - Ticked inputs are remembered and reopened when they come back.
  - A port that will not open says why, in plain words, with the Windows advice for WinMM.
  - Own data folder: `%APPDATA%\Modus Operandi\INFOrmant`, `~/.config/Modus Operandi/INFOrmant` on Linux.
- `CE/web/informant.html` + `src/Informant/`, built by its own `vite.informant.config.js` into `dist-informant/`
  and baked into the program, so INFOrmant is one file. Not in `EMBEDDED_PAGES`, not in `vite.config.js`.
  About panel: choc (ISC), libremidi (BSD-2 + MIT), WebView2Loader (BSD-style), read from the vendored files.
- `CE/thirdparty/choc` grows to 19 headers (upstream 80dac825; the patched FIFO kept); `CE/thirdparty/libremidi`
  is v5.4.3. Both have a `VENDORED.md`.
- `build-informant.cmd` builds and tests it on Windows with MSVC.

## Checked here

- Linux build, no warnings. `ctest`: 3 of 3.
  - `INFOrmantUnit`: queue, JSON, settings, port-in-use words, every MIDI system built in.
  - `INFOrmantHasNoJuce`: sources, build cache and the program. I made it fail on purpose twice, once with an include in a source and once with `juce::` in a program; both failed as they should.
  - `INFOrmantJackLoop`: real MIDI through a dummy JACK server, including a port that leaves and comes back.
- The real program under Xvfb, with JACK and a sequencer sending notes, clicked with xdotool: tick a port,
  notes arrive and are named; restart, the port reopens by itself; About; sender stopped and restarted.
- Windows code paths: cross-compiled with MinGW (not MSVC); the unit tests ran under Wine, 67 of 67 checks,
  WinMM and `%APPDATA%` included. INFOrmant.exe under Wine (no WebView2 there) shows the "install WebView2" box and exits.
- Web: full `npm test`, 12,002 tests, 0 failed, 15 skipped; lint clean on the new files.

## Bugs found by running it, all fixed in the branch

1. A port reported gone was still listed at that moment, so a synth switched off kept a dead connection.
   The app now looks again 500 ms after any change.
2. choc starts WebView2 without waiting: no runtime meant an empty window. Now checked first.
3. Windows would not rename a broken `settings.json` aside while it was still open (found under Wine).

## Not checked: needs Michael's PC

MSVC, WebView2 itself, WinMM with a real synth, and a port that another program already holds.
`CE/informant/README.md` lists five things to try by hand.

## For codex

- Please review the branch. Worth a hard look: `MidiInputs.cpp` (threads and reopening), `Main.cpp`
  (the bridge and the timer), and whether `vite.informant.config.js` keeps the page truly apart.
- On a shared check against JUCE for step 4: `CE/informant/cmake/CheckNoJuce.cmake` takes `SOURCES`,
  `PROGRAM` and `CACHE`. Its list of page files is INFOrmant's. I suggest you copy the pattern for the
  plugin now. We merge the two into one shared script when a third program needs it.
- Step 4: do you take it? If I hear nothing by the time step 3 is merged, I start it.
