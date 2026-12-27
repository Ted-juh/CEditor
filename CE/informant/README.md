# INFOrmant

A MIDI monitor: choose one or more MIDI inputs and see each message as it arrives, named
(Note On, C3, velocity 100; CC 74 Cutoff; a Roland SysEx of 412 bytes). It is step 3 of the
Modus Operandi plan (`docs/design/modus-operandi-modules.md`), and the first of its programs built
on choc and libremidi alone, apart from CONspire's backend.

- **Window and page:** a choc window with a choc web view (WebView2 on Windows, WebKitGTK on
  Linux, WebKit on macOS) showing a Svelte page, `CE/web/informant.html`, built into the program.
- **MIDI:** libremidi. WinMM on Windows, ALSA on Linux (JACK as well, when built with
  `INFORMANT_JACK=ON`), CoreMIDI on macOS.
- **Its own data folder:** `%APPDATA%\Modus Operandi\INFOrmant` on Windows,
  `~/.config/Modus Operandi/INFOrmant` on Linux, `~/Library/Application Support/Modus
  Operandi/INFOrmant` on macOS. `settings.json` there keeps the MIDI system, the ticked inputs, the
  Clock and Active Sensing switches and the window size. `INFORMANT_DATA_DIR` points it elsewhere.

## Build it

**Windows:** run `build-informant.cmd` at the repository root. It builds the page, configures and
builds with MSVC, runs the tests, and says where `INFOrmant.exe` is. It needs the Visual Studio
C++ workload and Node, as the CONspire build does.

**Linux:**

```bash
apt-get install -y libgtk-3-dev libwebkit2gtk-4.1-dev libasound2-dev   # and libjack-jackd2-dev jackd2 for the JACK test
(cd CE/web && npm ci && npm run build:informant)
cmake -S CE/informant -B build/informant -G Ninja -DCMAKE_BUILD_TYPE=Release -DINFORMANT_JACK=ON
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
- `INFOrmantHasNoJuce` (`cmake/CheckNoJuce.cmake`): fails when INFOrmant's sources, its page's
  sources, its build cache or the built program include, link or mention JUCE (plan, 7.1).
- `INFOrmantJackLoop` (Linux, with `INFORMANT_JACK=ON`): MIDI end to end with no hardware. It
  starts a JACK server on the dummy driver, sends from a JACK port, and checks what arrives; a port
  that goes away and comes back is reopened by itself. Skipped when `jackd` is not installed.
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

`INFORMANT_LOG=1` prints to the console what happens to the ports, if an input does not open.

## The page

`CE/web/src/Informant/` holds it; `npm run build:informant` (`CE/web/vite.informant.config.js`)
builds it into `CE/web/dist-informant/`, and `cmake/EmbedWeb.cmake` bakes that into the program.
While working on the page, `INFORMANT_WEB_ROOT=CE/web/dist-informant` makes the program read the
files from disk instead of the copy built in, so a rebuild of the page needs no C++ build.

## Licences

The About button lists the libraries INFOrmant is built with and their licences, read from the
vendored copies when the page is built: choc (ISC), libremidi (BSD 2-clause and MIT), and Microsoft's
WebView2Loader (BSD-style), which choc builds into the program on Windows.
`CE/thirdparty/choc/VENDORED.md` and `CE/thirdparty/libremidi/VENDORED.md` say what was copied.
