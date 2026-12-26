# Panel Probe

Step 4 of the Modus Operandi plan. This experimental stereo effect passes audio through unchanged.
Automating Cutoff in a host sends MIDI CC 74 on channel 1. Each instance saves its own value (0–127).
The current milestone uses the host's generic parameter controls. The editor page runs separately until the native window is connected.

## Build and test

From the repository root with CMake 3.25 or newer and a C++20 compiler, run the following.
On Windows use a Visual Studio 2022 x64 Developer shell with Ninja on the path.

```
cmake -S CE/plugin-probe -B build/probe -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/probe
ctest --test-dir build/probe --output-on-failure
```

The CLAP and VST3 bundles are in `build/probe/plugins`. Copy the complete VST3 folder.
The build is separate from the root project. It uses the sources under `CE/thirdparty` and
does not need to fetch SDKs. For development, `-DSDK_DIR=/path/to/sdks` overrides that directory.

The Plugin test drives the CLAP entry point in-process. It checks MIDI timing, stereo pass-through,
two instances, save and restore through short reads and writes, and retry after a full event queue.
It does not exercise a DAW. Some hosts ignore VST3 legacy MIDI CC output. Check routing in both formats.

## Editor page test

After installing the CE/web dependencies, run `node CE/plugin-probe/tests/EditorTest.mjs` from
the repository root. Set CHROMIUM_PATH to your browser executable if needed. This test supplies
mock native callbacks and checks two independent pages, parameter recall, pointer and keyboard
edits, and text input. A browser cannot verify shortcut handling inside a host.

## DAW checklist for the embedded build

Repeat for each supported format. Record the OS, host version, plugin commit, format and any
routing limitations with each result. Use a fresh project and a MIDI monitor downstream.

1. Load two instances. Set Cutoff to 24 and 72 respectively. Check the host controls and each
   editor agree. Moving one knob should leave the other alone.
2. Record a sweep and play it back with the editor closed. Check for channel 1 CC 74, values
   0 through 127, and unchanged stereo audio. Reopen during playback and check the dial follows.
3. Stop playback, restore the two distinct settings, save, close the host and reload the project.
   Check both values before touching a knob.
4. In the text field, type letters, spaces and digits, then edit with arrows and Backspace.
   Check that transport and host shortcuts stay idle. Click the arrangement and check shortcuts resume.
5. Close and reopen each editor ten times. Check for blank views, stale values or lost input.
   Remove one instance while the other is playing and confirm the remaining editor still works.

## Third-party notices

Distribute THIRD_PARTY_NOTICES.txt with test builds. The SDK origins, versions and file selections
are recorded under each library's VENDORED.md.
