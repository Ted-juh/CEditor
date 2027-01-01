# One Apple silicon session for the suite

Use Terminal in the Mac VM. Keep the same checkout through both Audio Unit checks.
If one program fails, save the error and continue with the independent checks.

Only want HoSTage installed? After steps 1 and 2, `bash build-hostage-mac.sh` builds it, makes the
installer and opens it.

## 1. Tools

Install Xcode Command Line Tools if missing. Wait for the installer to finish.
With Homebrew installed, run the remaining commands.

```sh
xcode-select --install
brew install cmake ninja node
sw_vers
uname -m
xcrun --show-sdk-path
cmake --version
node --version
```

Expect arm64, CMake 3.25 or newer and a current Node LTS or newer.
On failure send the first error and the version lines that worked.

## 2. Source

```sh
git clone --branch conspire https://github.com/Ted-juh/CEditor.git CONspire
cd CONspire
git log -1 --oneline
```

For an existing clean clone use `git switch conspire && git pull --ff-only`.
On failure send the Git error and current branch. Include the commit in all reports.

## 3. Pages

```sh
(cd CE/web && npm ci && npm run build && npm run build:informant && npm run build:interrogator && npm run build:forger)
```

On failure send the failed npm command and first error. Rebuild the pages before
configuring. INFOrmant and the player embed theirs, and the other apps copy theirs.

## 4. Configure and build from the repository root

The first configure downloads Lua and sol2. The space after `dls` in the quoted
argument is part of Apple's instrument ID.

```sh
cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DHOSTAGE_TEST_PLUGIN:STRING=AudioUnit:system \
  "-DHOSTAGE_TEST_PLUGIN_CLASS=AU-aumu-dls -appl"
cmake --build build/mac -j 2 -- -k 0
```

Run `NativeMidiTests --smoke` to list CoreMIDI port counts. On failure send the first
CMake error or the first compiler or linker error per failed target with its file
and line. Ninja continues independent targets so you can still try their apps.

## 5. Tests

```sh
ctest --test-dir build/mac -C Release --output-on-failure
```

HoSTageWorkerPrograms starts the scanner and worker with the system instrument.
On failure send the test names and the relevant part of
`build/mac/Testing/Temporary/LastTest.log`. Report a skipped worker test too.

## 6. Open each app

```sh
open build/mac/CE/conspire/CONspire.app
open build/mac/CE/informant/INFOrmant.app
open build/mac/CE/interrogator/Interrogator.app
open build/mac/CE/forger/Forger.app
open build/mac/CE/hostage/HoSTage.app
open build/mac/PanelPlayer.app
```

Check that each window draws its own page and responds to a click. Look for
profiles in CONspire and Interrogator. PanelPlayer should show QA-08. Quit and
reopen HoSTage after scanning. Check that both helper programs are in
`HoSTage.app/Contents/MacOS`. Sound and the file dialogs are checked in step 7.
No physical MIDI device is needed for the window checks.

On failure send the app name and a screenshot. For a crash or blank window,
run its executable in Terminal, for example
`build/mac/CE/hostage/HoSTage.app/Contents/MacOS/HoSTage`, and send the first error.

## 7. Sound through HoSTage, and the Open and Save dialogs

The CoreAudio device layer (`CE/core/audio/src/CoreAudioSystem.cpp`) and the Mac file
dialogs (`CE/conspire/src/PlatformMac.mm`) were written on Linux and have not been compiled
on a Mac before this run. A build error in either is the first thing to send.

**Sound**

1. Run the audio test on its own:
   `ctest --test-dir build/mac -C Release -R caAudio --output-on-failure`.
   It lists the Mac's audio devices, then runs the default output for a moment
   (silence, nothing is heard). Expect `all passed`. A VM with no audio device lists
   none and still passes; say so if it does.
2. Open HoSTage and go to **Audio & MIDI**. Set Driver to `CoreAudio`, Output to the
   Mac's speakers or the VM's output, Sample rate 48 kHz, Buffer 256.
   If macOS asks for microphone access, allow it: HoSTage opens the default input too.
3. Load Apple's DLSMusicDevice on a part (the instrument of the Audio Unit checks in
   step 8) and play notes on the on-screen keyboard. Expect sound, and the Out 1/2
   meter in Audio & MIDI moving.
4. Set Buffer to 128, then 512, then Sample rate to 44.1 kHz. Play a few notes after each.
5. Optional, with a USB or Bluetooth output: choose it, play, then unplug or disconnect it.
   HoSTage should say the device is gone and keep running.

On failure send: the caAudio test output, the message HoSTage shows, the lists under
Output, Sample rate and Buffer, and the first lines HoSTage prints when started from
Terminal (`build/mac/CE/hostage/HoSTage.app/Contents/MacOS/HoSTage`). For no sound with
no error, also send `system_profiler SPAudioDataType`.

**Open and Save in CONspire**

1. File > Open Panel. Expect a Mac Open panel in Documents, where only `.conspire`
   files can be chosen and folders still open. Cancel: nothing happens.
2. File > Import Device Profile... Expect `.mo-device.json` and `.json` files enabled
   and other files greyed.
3. Make or open a panel, then File > Save As... Expect a Save panel. Type a name
   without an ending and save: the file ends in `.conspire`. Save As again with the
   same name: the panel asks before replacing it.
4. Open the saved panel with File > Open Panel. It should open.
5. HoSTage, Interrogator and Forger use the same dialogs. In Forger, Open... and
   Save As... once each are enough. In Interrogator, **Show folder** should open
   the profiles folder in Finder.
6. A file the page saves: in CONspire, export a component (or a control set) from its menu.
   Expect a new file in your Downloads folder, under the name the page gave it; a second export
   of the same thing gets " 2" in its name. This code was written off the Mac and never
   compiled, so a compile error here belongs to `CE/core/window/src/mac/WebViewMac.mm`
   (the `WKDownloadDelegate` methods).

On failure send: which menu item, a screenshot of the panel (or of the window when no
panel came up), and what CONspire printed in Terminal
(`build/mac/CE/conspire/CONspire.app/Contents/MacOS/CONspire`).

## 8. Audio Units

- [HoSTage host checks](../CE/hostage/docs/au-mac-checklist.md#4-configure-and-build).
  Start at step 4 for the separate host build. Send the failing command and worker
  output, including the unit ID.
- [Exported QA-08 instrument](../CE/plugin-probe/README.md#auv2-on-apple-silicon-first-draft).
  Build the component separately and check its Cocoa view, parameter changes and
  project recall. Send the first build error, failing auval section or host name
  and a screenshot of the view.
