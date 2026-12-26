# Panel Probe

Step 4 of the Modus Operandi plan. This experimental stereo effect passes audio through unchanged.
Automating Cutoff in a host sends MIDI CC 74 on channel 1. Each instance saves its own value (0–127).
The current milestone uses the host's generic parameter controls. The embedded editor is still to come.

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

## Third-party notices

Distribute THIRD_PARTY_NOTICES.txt with test builds. The SDK origins, versions and file selections
are recorded under each library's VENDORED.md.
