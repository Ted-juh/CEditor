# HoSTage macOS port — prepared on Windows, not yet built on macOS

2026-11-29. Branch: `feature/macos`. Base: local `main`, `a21b3729`.
Separate worktree: `C:/dev/worktrees/hostage-macos`.
The existing Windows checkout and its uncommitted work were not changed.

This is source preparation for a standalone Mac preview, **not a verified Mac release**.
No Mac executable has been compiled or run. Heavy builds, CI, publishing, signing and
notarization were not run. The owner can continue working in Windows.

## Prepared implementation

| Area | Implementation | Still needs macOS verification |
| --- | --- | --- |
| Build | Intel and universal presets, native juceaide bootstrap, patched vendored JUCE modules retained | Apple compiler/SDK compatibility, full link, embedded UI |
| Worker audio transport | POSIX shared memory plus nonblocking FIFO wake endpoints; existing audio layout and sequence protocol retained | Cross-process tests, timing at small buffers, FIFO behavior on Darwin |
| Worker lifetime | `kqueue` process-exit monitoring plus parent identity check and independent watchdog | Host crash while constructor/editor/audio hangs; worker exits and endpoints disappear |
| Plug-in editors | Worker-owned native top-level window; host placeholder can reopen/raise it by double-click | Focus, resizing, close/reopen, plug-in-specific behavior, hiding when rack closes |
| Scanning | System and per-user Mac VST3 paths; thin and universal Mach-O architecture detection | Scanner loading real Intel/ARM plug-ins, wrong-architecture diagnostics |
| CTRL49 | CoreMIDI device/entity discovery, JUCE MIDI input, paced CoreMIDI display output, lights, disconnect detection | Actual endpoint order, USB passthrough, SysEx pacing, display/encoder feedback, reconnect |
| Bundle | Scanner and worker beside the executable in `Contents/MacOS`, editor manifest, microphone description | Launch from Finder and outside the checkout; permission prompts |
| Distribution | Stage-copy script, explicit inside-out signing, optional notarization via Keychain profile, ZIP and checksum | Developer ID credentials, signed third-party plug-in loading, Gatekeeper on a fresh Mac |

The Windows and Linux transports remain separate. The Mac transport does not replace the
Linux futex implementation. Mac's audio-thread wake is one nonblocking write; it never waits
for a worker response. A full FIFO means a wake is already pending. Worker-side polling uses
a bounded deadline and drains pending wake bytes; sequence numbers remain authoritative.
Mapping names fit Darwin's short POSIX shared-memory name limit. FIFO/control paths live in
an owner-only directory. Duplicate host creation refuses existing resources without deleting
them. After worker attachment the named shared-memory object is unlinked. Normal shutdown
and the parent-death watchdog remove the FIFO paths. Killing both processes before the worker
has attached can still leave private IPC files; no broad automatic temp-folder deletion was added.

The Mac watchdog reaps the worker itself. It does **not** provide Windows Job Object semantics
for vendor-spawned subprocesses, and the Windows minidump path remains Windows-only. These
are release-hardening differences, not claims of equivalent containment.

## Preview boundaries

- Standalone HoSTage with native Mac VST3s. No Audio Units, Windows VST bridging, Intel-to-ARM
  plug-in bridge, or Mac export-toolchain port was added.
- Plug-in editors are separate windows. Cross-process `NSView` pointers are never dereferenced
  by the host, and no Mac editor screenshot capture is claimed.
- CTRL49's provisional four-cable map comes from the established Linux USB mapping:
  display output 1, private controls input 3, blue lights output 4. CoreMIDI ordering is **not
  yet observed on hardware**. Discovery refuses ambiguous devices or an unexpected cable count.
  Capture the endpoint inventory before the first hardware test. The private control source is
  excluded from the rack's automatically enabled MIDI inputs.
- Presets provisionally use a macOS 12.0 deployment target, **not a tested minimum OS promise**.
  Change it after learning the VM version and checking the compiler, SDK and webview. Building
  on a newer SDK does not prove the app runs on the deployment target.
- One universal `.app` includes Intel and ARM64 slices. All three executables must have the
  intended slices. Each worker must load plug-ins matching its executing architecture. An Intel
  VM cannot validate native ARM execution, physical audio latency, or ARM memory behavior.
- Real-time scheduling, high-load stability, audio-input permission behavior and suspend/resume
  are acceptance checks still to do. The FIFO implementation is a portability starting point,
  not a measured low-latency result.

## When the macOS VM is available

First collect:

```sh
sw_vers
uname -m
xcode-select -p
xcrun --find clang++
xcrun clang++ --version
```

The first target is the owner's Intel VM. Install Apple development tools compatible with its
macOS version, plus CMake 3.24+, Ninja, Git and Node/npm (Node 22 matches the existing Linux
workflow). The scripts check for tools; they do not install system packages. Full Xcode may be
needed for the selected SDK/signing workflow. Select its developer directory before building.

Use an **independent checkout of `feature/macos`** inside the VM. Do not build through the
original Windows working directory or reuse its build cache. Copy/transfer the branch once a
connection method has been arranged. These commands assume the repository root:

```sh
# Native build-time juceaide, from the pinned JUCE 8.0.7 tag.
# Application modules still come from this repository, preserving its JUCE patches.
bash tools/macos/bootstrap-tools.sh

# Installs this checkout's web dependencies, bundles the interface, then builds the app.
# Defaults to two compiler jobs. This is the deferred heavy work.
bash tools/macos/build.sh intel
```

Expected app path:
`build/hostage-macos-intel/CEHostStandalone_artefacts/Release/HoSTage.app`.
The scripts and this path are prepared from the build configuration; they await a real Mac run.
If the app target is built directly, use `HoSTageMac` afterward to refresh both helper binaries.

Build and run the transport/architecture and existing worker protocol tests before loading
third-party code:

```sh
cmake --build build/hostage-macos-intel --config Release --parallel 2 --target \
  CEditorPluginWorkerMacTransportTests CEditorMachOArchitecturesTests \
  CEditorPluginWorkerProtocolTests CEditorPluginWorkerDataPlaneTests \
  CEditorPluginWorkerBlockBridgeTests
ctest --test-dir build/hostage-macos-intel -C Release --output-on-failure \
  -R '^(PluginWorkerMacTransport|MachOArchitectures|PluginWorkerProtocol|PluginWorkerDataPlane|PluginWorkerBlockBridge)$'
```

`PluginWorkerMacTransport` covers duplicate-resource refusal, timeouts, coalescing, ownership
transfer, actual child-process attachment/data publication, and cleanup. It was added but **not run**.
The existing real-VST smoke target is enabled by the presets but is not a default test:

```sh
cmake --build build/hostage-macos-intel --config Release --parallel 2 \
  --target CEditorPluginWorkerRealVstSmoke
# Run with the scanner, worker and a native Intel Mac VST3 path; see the harness usage.
```

Then perform these attended checks, recording macOS, architecture, plug-in and device versions:

1. Launch the app from Finder. Verify the populated rack and settings without a dev server.
2. Scan a known native Intel Mac VST3, load it, play notes and verify audio. Start with a generous
   buffer before testing small buffers. Save/reopen the rack and verify parameter/preset state.
3. Open the plug-in's window; move, resize, type, close and reopen it. Close the rack with the
   window open. Repeat with at least two different plug-in vendors.
4. Force-quit a worker and confirm the rack survives and its part reports failure. Force-quit
   HoSTage and confirm no live worker remains. Repeat during editor construction/state changes.
5. Test audio device changes, audio-input permission, MIDI unplug/reconnect and sleep/wake.
6. Before enabling the CTRL49 surface, collect `swift tools/macos/list-midi.swift`. Verify the
   four cables against the provisional mapping. Test display startup, encoder feedback in both
   directions, blue lights, large display transfers, disconnect/reconnect and multiple instances.
7. Move a packaged app outside the checkout and repeat launch/scanning/playback. This detects
   accidental resource/helper discovery through the source tree.

For ARM preparation, `bash tools/macos/build.sh universal`. Inspect all three executable slices
with `lipo -archs`. Only a physical Apple-silicon test makes ARM execution/performance verified.
One M-series Mac is enough for the initial native pass; no claim of testing every M generation.

## Packaging after the build works

```sh
# Creates a new destination, makes an ad-hoc signed development copy and ZIP.
bash tools/macos/package.sh build/hostage-macos-intel build/mac-preview-1

# For a later public distribution only, with configured Developer ID credentials:
HOSTAGE_SIGN_IDENTITY='Developer ID Application: YOUR IDENTITY' \
HOSTAGE_NOTARY_PROFILE='YOUR_KEYCHAIN_PROFILE' \
  bash tools/macos/package.sh build/hostage-macos-universal build/mac-distribution-1
```

The destination must not exist. Packaging does not overwrite the build tree. Signing covers
scanner/worker first and the app last. Library-validation relaxation applies to the processes
loading third-party plug-ins; the app gets the audio-input entitlement. No blanket JIT or
unsigned-executable-memory exception was added. Determine any additional vendor requirements
from actual signed-build tests. Notarization is explicit via a Keychain profile; no credentials
are stored in scripts. A development/ad-hoc ZIP is not a notarized release.

## Windows verification completed

- Compiled and ran the standalone C++ Mach-O parser test using g++ (no JUCE/application build).
  Covers thin and universal headers, both byte orders, 32/64-bit tables, truncation and bad counts.
- Existing `hostProductBuild.test.js` and `hostageBranding.test.js`: **41 passed, 0 failed**.
- `bash -n` accepted all three Mac shell scripts using Git for Windows' Bash.
- CMake preset listing parsed; Mac configure presets are correctly unavailable on Windows.
- JSON/plist parsing and `git diff --check` are part of the final preflight.
- An attempted additional `hostageDataFolders.test.js` run could not load `svelte`: this clean
  worktree has no installed web dependencies. It was not counted as a pass. No dependency install
  or web build was done merely to rerun that unrelated check.
- macOS source, Swift inventory, full CMake configuration, app build, runtime tests, hardware,
  signing and notarization remain unverified. The main checkout was not built or modified.

## Reference points

- [Apple: universal macOS binaries](https://developer.apple.com/documentation/apple-silicon/building-a-universal-macos-binary)
- [Apple: kqueue process-exit monitoring](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/kqueue.2.html)
- [Apple: CoreMIDI object properties](https://developer.apple.com/documentation/coremidi/midi-object-properties)
- [Apple: third-party library validation entitlement](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.security.cs.disable-library-validation)
- [Apple: Developer ID distribution](https://developer.apple.com/developer-id/)
