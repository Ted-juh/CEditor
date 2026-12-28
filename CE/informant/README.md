# INFOrmant

A MIDI monitor: choose one or more MIDI inputs and see each message as it arrives, named
(Note On, C3, velocity 100; CC 74 Cutoff; a Roland SysEx of 412 bytes). It is step 3 of the
Modus Operandi plan (`docs/design/modus-operandi-modules.md`), and the first of its programs built
apart from CONspire's backend.

- **Window and page:** our own window and web view, `CE/core/window` (WebView2 on Windows,
  WebKitGTK on Linux, WebKit on macOS), showing a Svelte page, `CE/web/informant.html`, built into
  the program.
- **MIDI:** libremidi. WinMM on Windows, ALSA on Linux, CoreMIDI on macOS. Not JACK: an
  end-to-end test over a JACK server lost and doubled messages under load, and closing a port
  could crash inside libjack itself (a race in JACK2), so it was dropped (2026-12-27). ALSA ports
  are there under PipeWire and JACK desktops too.
- **MIDI out and thru:** one output, picked under Output. An input ticked "Thru" passes what
  arrives on it on to the output as it arrives, so INFOrmant can sit between a DAW and a synth
  (a virtual cable such as loopMIDI in, the synth out) and show what goes by. "Send a test note"
  plays middle C on the output. The output's MIDI client is called "INFOrmant Out", so a
  patchbay tells inputs and output apart.
- **Its own data folder:** `%APPDATA%\Modus Operandi\INFOrmant` on Windows,
  `~/.config/Modus Operandi/INFOrmant` on Linux, `~/Library/Application Support/Modus
  Operandi/INFOrmant` on macOS. `settings.json` there keeps the MIDI system, the ticked inputs, the
  output and the inputs passed on to it, the Clock and Active Sensing switches and the window size. `INFORMANT_DATA_DIR` points it elsewhere.

## Build it

**Windows:** run `build-informant.cmd` at the repository root. It builds the page, configures and
builds with MSVC, runs the tests, and says where `INFOrmant.exe` is. It needs the Visual Studio
C++ workload and Node, as the CONspire build does.

**Linux:**

```bash
apt-get install -y libgtk-3-dev libwebkit2gtk-4.1-dev libasound2-dev
(cd CE/web && npm ci && npm run build:informant)
cmake -S CE/informant -B build/informant -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/informant
ctest --test-dir build/informant --output-on-failure
```

`CE/informant` is a CMake project of its own and the root `CMakeLists.txt` does not add it, so a
configure here never finds CONspire's backend libraries at all.

## Install it

**Windows:** `powershell -ExecutionPolicy Bypass -File .\tools\scripts\package-informant.ps1`
builds INFOrmant as above, then compiles `tools\installer\INFOrmant.iss` with Inno Setup 6 into
`build\package\installer\INFOrmant-Setup-<version>.exe` (`-SkipBuild` uses the program already
built). The installer is a product of its own under "Modus Operandi" (its own AppId, so Apps &
features lists it apart from CONspire and HoSTage), puts `INFOrmant.exe` and the licences in
`C:\Program Files\Modus Operandi\INFOrmant`, adds a Start menu entry, and installs WebView2 only
where it is missing, when the offline WebView2 installer was placed at
`tools\installer\thirdparty\MicrosoftEdgeWebView2RuntimeInstallerX64.exe` (as for HoSTage).
Uninstalling leaves the data folder, with its settings and the Stash's patches.

**Linux:** after building, `cmake --install build/informant --prefix ~/.local` (or `sudo cmake
--install build/informant` for `/usr/local`) puts `INFOrmant` in `bin/`, a menu entry in
`share/applications` and the icon in `share/icons/hicolor/scalable/apps`.

The icon is `packaging/informant.svg`; `packaging/informant.ico` is drawn from it at 16 to 256
pixels and built into the program on Windows.

## Tests

- `INFOrmantUnit`: the message queue (Clock and Active Sensing filtered until asked, a flood capped
  and counted, a long SysEx cut and its length kept), the JSON the page reads, the settings file
  (round trip, a broken file set aside, names outside ASCII), the words for a port in use, which
  port a tick or a remembered name means when two share a name (`PortSelection.h`), that MIDI
  played before the page listens is kept for it (`PageDelivery.h`), and the MIDI inputs on every
  MIDI system the build has, working or not.
- `INFOrmantMidiLoop` (`tests/MidiLoopTest.cpp`): the inputs and the output end to end, on a MIDI
  system of INFOrmant's own (`tests/TestMidiSystem.h`, behind the same `MidiSystem.h` that libremidi
  fills): an input ticked, carrying a note, a controller and a SysEx, and closed when unticked; a
  synth that goes and comes back, reopened by itself; two programs' ports of the same name, and two
  identical synths; a port another program holds; the output sending, passing a synth on (thru),
  and reopened when its receiver comes back; nothing left open at the end. The same on every run,
  with no sound card.
- `INFOrmantHasNoJuce` (`cmake/CheckNoJuce.cmake`): fails when INFOrmant's sources, its page's
  sources, its build cache or the built program include, link or mention JUCE (plan, 7.1).
- `CE/web/test/informantPage.test.js`: the page's MIDI names, the list, the find box, the licences,
  and that the page imports nothing of CONspire's editor.

## Try by hand (Windows, with a synth)

What the tests here cannot do:

1. Tick your synth's input, play: each note, knob and the SysEx of a patch dump should appear.
2. Open the same port in CONspire or a DAW first, then tick it in INFOrmant: the port's line should
   say that another program may be using it, and what to do.
3. Switch the synth off and on: the input should say "not connected", then reopen by itself.
4. Close INFOrmant and start it again: the same inputs should be ticked and open.
5. Turn on Clock with a sequencer running: the clock should appear; turn it off and it goes.
6. Pick your synth's output and press "Send a test note": the synth should play middle C.
7. With a DAW sending to a loopMIDI port: tick that port and its "Thru", pick the synth as output,
   and play from the DAW. The synth should play, and INFOrmant should show each message.
   Unticking "Thru" should stop the synth hearing it; the list keeps showing it.
8. Close INFOrmant and start it again: the same output and "Thru" should be back.

`INFORMANT_LOG=1` prints to the console what happens to the ports, if an input does not open.

## The page

`CE/web/src/Informant/` holds it; `npm run build:informant` (`CE/web/vite.informant.config.js`)
builds it into `CE/web/dist-informant/`, and `cmake/EmbedWeb.cmake` bakes that into the program.
While working on the page, `INFORMANT_WEB_ROOT=CE/web/dist-informant` makes the program read the
files from disk instead of the copy built in, so a rebuild of the page needs no C++ build.

## Licences

The About button lists the libraries INFOrmant is built with and their licences, read from the
vendored copies when the page is built: choc (ISC), libremidi (BSD 2-clause and MIT), and Microsoft's
WebView2Loader (BSD-style), which the program loads on Windows (`CE/thirdparty/webview2`).
`CE/thirdparty/choc/VENDORED.md` and `CE/thirdparty/libremidi/VENDORED.md` say what was copied.

## Stash

Click **Stash** on a complete SysEx row, enter a patch name and click **Save .syx**.
The file contains the original MIDI bytes in the Stash folder beside settings.json.
Use up to 64 letters A–Z, digits, spaces, underscores or hyphens. Saving never replaces a file.
**Delete** asks for confirmation. Clearing the monitor leaves saved patches alone.

The monitor shows the first 1,024 bytes. For larger messages the program keeps up to 128
recent complete dumps in memory, within an 8 MiB budget. Each message must be smaller than
1 MiB. If a capture has expired, receive it again. An incomplete message cannot be saved.

**Send** needs an open output from the MIDI output feature. Check the destination shown
above the list before sending. A synth can change its current patch when it receives a dump.
