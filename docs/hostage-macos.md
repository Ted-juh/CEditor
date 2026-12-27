# HoSTage macOS port — Intel development preview

2026-11-29. Branch: `feature/macos`. Base: local `main`, `a21b3729`.
Separate worktree: `C:/dev/worktrees/hostage-macos`.
The existing Windows checkout and its uncommitted work were not changed.

An Intel development preview was compiled, packaged and launched on 2026-11-29 in the
Windows-hosted copy of the owner's macOS VM. The original Linux VM was not changed.
This is **not a public Mac release**: the app is ad-hoc signed, not notarized; Apple Silicon,
physical audio/MIDI hardware and older macOS versions remain untested.

## Verified Intel VM build

- Guest: macOS 26.7.3 (25G342), x86_64, 32 GB RAM, 8 CPUs.
- Tools: AppleClang 21.0.0.21000101 / Command Line Tools 26.6, CMake 4.5.1,
  Ninja 1.13.2, Node 22.23.5, npm 10.9.9, native JUCE 8.0.7 juceaide.
- Independent guest checkout: `/Users/tedjuh/Developer/hostage-macos`, branch `feature/macos`.
  Portable tools are under `~/Developer/hostage-tools`; source its `env.sh` before rebuilding.
- `bootstrap-tools.sh` and `build.sh intel` completed (the initial configure exposed the
  missing macOS `BUNDLE DESTINATION`; the resumed configure/build passed after the fix).
- All five native tests passed: MachOArchitectures, PluginWorkerMacTransport,
  PluginWorkerProtocol, PluginWorkerDataPlane and PluginWorkerBlockBridge.
- Dexed 1.1.1 from its official release passed the real-VST smoke both with build-tree
  helpers and with the signed helpers in the installed app: isolated scan, handshake,
  64 blocks at 48 kHz / 256 samples, 17,002 bytes of state restored, 2,264 parameters.
  This proves the processing/state path ran; it is not a listening or latency assessment.
- Packaging exposed a manifest in `Contents/MacOS`; it now belongs in `Contents/Resources`,
  which the existing manifest loader already searches. Ad-hoc signing and
  `codesign --verify --deep --strict` then passed.
- Installed outside the checkout at `~/Applications/HoSTage.app`. Launch succeeded;
  the VM's QMP framebuffer showed the embedded rack, keyboard, library and settings controls.
  The header selected Apple Virtual Sound Device at 48 kHz / 512 samples.
  Windows window capture returned a stale desktop, so visual verification used the VM's
  own framebuffer. Interactive plug-in-editor checks remain to do.
- No GitHub push, CI change, merge, Developer ID signing or notarization was performed.

To rebuild inside this VM:

```sh
source ~/Developer/hostage-tools/env.sh
cd ~/Developer/hostage-macos
bash tools/macos/build.sh intel
bash tools/macos/package.sh build/hostage-macos-intel build/mac-preview-next
```

Use a new packaging destination each time. Copy the resulting app into `~/Applications`
with the running app closed. The first successful package is in `build/mac-preview-2`.
Dexed was installed only in the guest user's `~/Library/Audio/Plug-Ins/VST3` for testing;
it is not included in the HoSTage package.

## Prepared implementation

| Area | Implementation | Still needs macOS verification |
| --- | --- | --- |
| Build | Intel and universal presets, native juceaide bootstrap, patched vendored JUCE modules retained | Apple compiler/SDK compatibility, full link, embedded UI |
| Worker audio transport | POSIX shared memory plus nonblocking FIFO wake endpoints; existing audio layout and sequence protocol retained | Cross-process tests, timing at small buffers, FIFO behavior on Darwin |
| Worker lifetime | `kqueue` process-exit monitoring plus parent identity check and independent watchdog | Host crash while constructor/editor/audio hangs; worker exits and endpoints disappear |
| Plug-in editors | Remote layer in sidebar or explicit floating host window; vendor code stays in worker | Wider vendor/OS coverage, GPU-only views, Retina/multiple displays and IME |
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
- Plug-in editors use a remote raster/layer bridge with non-public Mac APIs. The host
  never dereferences worker NSView pointers. Library editor thumbnails are not validated.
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
The Intel build and this app path were verified in the VM above.
If the app target is built directly, use `HoSTageMac` afterward to refresh both helper binaries.

Build and run the transport/architecture and existing worker protocol tests before loading
third-party code:

```sh
cmake --build build/hostage-macos-intel --config Release --parallel 2 --target \
  HoSTagePluginWorkerMacTransportTests CONspireMachOArchitecturesTests \
  HoSTagePluginWorkerProtocolTests HoSTagePluginWorkerDataPlaneTests \
  HoSTagePluginWorkerBlockBridgeTests
ctest --test-dir build/hostage-macos-intel -C Release --output-on-failure \
  -R '^(PluginWorkerMacTransport|MachOArchitectures|PluginWorkerProtocol|PluginWorkerDataPlane|PluginWorkerBlockBridge)$'
```

`PluginWorkerMacTransport` covers duplicate-resource refusal, timeouts, coalescing, ownership
transfer, actual child-process attachment/data publication, and cleanup. It passed in the Intel VM.
The existing real-VST smoke target is enabled by the presets but is not a default test:

```sh
cmake --build build/hostage-macos-intel --config Release --parallel 2 \
  --target HoSTagePluginWorkerRealVstSmoke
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
- These were the original Windows-only preparation checks. The subsequent Intel Mac build,
  native tests, packaged smoke and launch are recorded above. Hardware, ARM execution, older
  macOS and notarization remain unverified. The main checkout was
  not built or modified.

## Three-plugin Intel VM validation (2026-11-30)

The first preview used separate worker-owned windows. Its original lifecycle
checks below did not validate native-sidebar embedding. The remote-sidebar
implementation and its separate validation are recorded in the following section.

The installed ad-hoc preview was tested with Dexed 1.1.1 and Surge XT 1.3.4 as
instruments, and TDR Nova 2.2.3 as an insert on Surge XT. A valid Pro licence
was installed through the normal licence panel before this test.

- All three ran simultaneously. Each native editor opened, closed through its
  macOS close button, and reopened through the host's double-click action.
- Fixed worker foreground activation on Mac when opening/reopening an editor:
  ordering its NSWindow alone left it behind the host. That preview called
  `juce::Process::makeForegroundProcess()` before bringing the frame forward.
- Saved a rack to the Library, removed both instrument parts (including Nova),
  and restored the saved rack. All three plugin state hashes matched exactly.
- Quit with Save rack, relaunched the installed app, and checked all three
  workers reached ready. State hashes still matched; Nova's editor reopened.
- Earlier scanner, processing, state and finite/nonzero audio probes passed
  for all three plugins. These are not physical audio/MIDI or listening tests.

Apple-silicon execution, physical hardware, older macOS, Nova sidechain routing,
long-duration stability and notarized distribution still need validation.

## Isolated native sidebar (2026-11-30)

The native-pane action now embeds the vendor editor in HoSTage's sidebar.
Vendor code still executes in a separate worker. The explicit floating-editor
button still opens a host-owned floating window containing the same remote view.

Implementation:
- An invisible AppKit worker view is rasterized at up to 30 Hz and published
  through CAContext/CALayerHost; no screen-recording permission is required.
- The host forwards mouse, drag, wheel and key events over the existing control
  channel. Worker-local hit-test routing lets vendor frameworks handle those
  events; vendor popup menus remain native and use the pane's screen position.
- Closing detaches the remote layer and parks the local editor. Reopening reuses
  it. Mac close is queued rather than synchronously blocking the host on AppKit.
- Workers disable App Nap for their lifetime using JUCE's scoped activity guard.
  Hidden workers otherwise exhibited multi-second message-loop delays. Those
  delays were absent in the follow-up run; a 263 ms Surge startup dispatch was
  still recorded, so this is not a latency benchmark.

Validation in the Intel VM (macOS 26.7.3), ad-hoc build `mac-embed-18`:
- Dexed 1.1.1, Surge XT 1.3.4 and TDR Nova 2.2.3 render in the sidebar, close and
  reopen. Repeated reopen keeps each worker generation unchanged.
- Exercised Dexed Mono and its native preset menu, Surge's scene/pitch controls,
  Nova's EQ graph and numeric text entry. Reopened editors retain the edits.
- Dexed also switches to the explicit floating view and back to the sidebar.
- Saved a Library rack, removed both parts (including Nova), restored it, then
  saved and restarted HoSTage. All three serialized states match the saved
  manifest byte-for-byte. Nova's 713 Hz / 5 dB band remains visible after restore.
- Deliberately sent SIGKILL to Nova's verified worker while its sidebar was open.
  HoSTage kept the same PID, recovered Nova, and reopened its sidebar with the
  saved settings. Worker-exit/close-error messages at this test point are expected.
- Five native tests passed: protocol, shared data plane, block bridge, Mac
  transport and Mach-O architecture parsing. Build and ad-hoc packaging passed.

Restored state hashes:
- Dexed: `4c4791a8641bbcf0-22716`
- Surge XT: `eb94aea78dd31afc-92656`
- TDR Nova: `998b54740baa9a6-6952`

This remains a preview. CAContext/CALayerHost are non-public macOS interfaces,
checked at runtime; an unavailable bridge reports editor failure, not an
in-process fallback. OS updates and other vendor frameworks require validation.
GPU-only/Metal/OpenGL editors, IME composition, drag/drop, accessibility, Retina
and multiple displays are not covered by these three plugin tests. Large native
editors use the existing pane scrolling (Surge exceeds the pane width here).
Apple silicon, physical audio/MIDI, older macOS, long-duration use and notarized
distribution remain unverified. No licence bypass was introduced.

The layer transport follows the approach documented in Chromium's
[remote-layer API](https://chromium.googlesource.com/chromium/src/+/refs/tags/128.0.6613.182/ui/base/cocoa/remote_layer_api.h).
JUCE's activity guard uses Apple's
[user-initiated activity](https://developer.apple.com/documentation/foundation/processinfo/activityoptions/userinitiatedallowingidlesystemsleep)
to keep the hidden worker active while allowing system idle sleep.

## Sidebar overflow follow-up (2026-11-30)

Mac native views now clip their top, bottom and right edges to the JUCE ancestor
viewports, keeping adjacent editor headers and both scrollbars unobstructed.
The left edge deliberately remains free to slide out over the workspace, matching
the existing Windows/Linux behaviour; the outer host window still clips it.
Forwarded input accounts for the clipped view offset. Editor scrollbar thickness
is now 24 logical pixels in the sidebar and floating editor windows.

Built, packaged and installed as `mac-scroll-2`. In the Intel VM, stacked Dexed,
Surge and Nova, dragged the vertical bar to Nova, then dragged Surge's horizontal
bar fully right: its whole native editor slid left over the workspace while both
bars stayed visible. Surge's native menu still opened at the correct coordinates.
The installed bundle passed deep/strict ad-hoc signature verification.

## Hidden worker Dock entries (2026-11-30)

The Mac worker explicitly creates NSApplication and selects the Accessory
activation policy before loading vendor code. The main app stays Regular.
This keeps workers out of the Dock while allowing editor focus and native menus.
Using NSApp before its first creation would silently skip the policy change.

Built and installed `mac-dock-2`. With Dexed, Surge and Nova loaded and their
sidebar editors open, NSWorkspace reported one Regular HoSTage and three
Accessory workers. The Dock showed only the main app entry. Surge's native menu
opened after scrolling/panning, and all three workers remained Accessory after
interaction. The package passed deep/strict ad-hoc signature verification.

## Full-width controls and reachable editor headers (2026-11-30)

The standalone Mac shell keeps the web page full-width and reserves dock space
only below the global controls and keyboard. The page reports that boundary as
a viewport fraction, so resizing and keyboard layout changes follow the actual
DOM layout. An AppKit wrapper masks the native WebView over the dock and passes
pointer events through to JUCE; the rack and its lower inspector reserve the
same width. Other shells retain their existing split layout.

Native editor card headers stay pinned while their card scrolls upward. The
`>>` button returns an expanded editor to the sidebar; `×` closes its editor.
The vendor view remains clipped below the pinned controls.

Built and installed `mac-layout-4`. Verified full-width header/keyboard with
Dexed, Surge XT and Nova open, lower inspector sizing, vertical scrolling,
Surge's leftward fly-out and return button, editor close/reopen, and resizing
the app to a shorter window. The scrolled Surge header remained accessible
above its clipped native content. The dock bridge unit test and five native
worker/Mach-O tests passed; deep/strict signature verification passed. A new
Documents permission prompt initially interrupted Surge loading after bundle
replacement; allowing access and restarting restored the existing rack.

## Independent Rack toolbar pane toggles (2026-11-30)

The existing Plug-ins button is now available regardless of the lower dock's
selected tab and independently hides/shows the instrument/effect browser.
The Mac standalone adds VST3 pane beside it to hide/show the entire native
editor stack without destroying editors or unloading processors. Opening an
editor explicitly reveals the pane again. Visibility is a session UI choice.
All prior header, clipping, scrollbar, fly-out and pinned-control fixes remain.

Built and installed `mac-toggles-1`. Tested the browser toggle on Sounds and
Inserts, and native hide/show with Dexed, Surge XT and Nova open. Both hidden
panes return their space to the rack. The native stack restored its vertical
scroll and Surge's horizontal fly-out position; all three worker PIDs remained
unchanged. The dock bridge unit test and bundle signature verification passed.

## Mac plug-in screenshot thumbnails (2026-11-30)

Mac isolated editors now supply a PNG from the worker's complete rendered vendor
view through an editorSnapshot control message. The worker scales it to at most
256 pixels per edge before sending it. The existing snapshot code rejects blank
images, caches accepted images and updates both rack and catalogue tiles.
This does not photograph the desktop or require screen-recording permission,
and sidebar clipping/scrolling cannot crop the saved image. A plug-in without
cached artwork receives a screenshot after its editor is opened.

Built and installed `mac-thumbnails-1`. Dexed, Surge XT and TDR Nova produced
256x199, 256x159 and 256x184 PNGs respectively. Verified the real images in rack
and plug-in browser tiles and their persistence across an app restart. Five
native tests passed, including the new snapshot-message round-trip assertion.

## Surge library presets and selected outlines (2026-11-30)

Surge XT FXP patches are identified by their cjs3 envelope and validated sub3
payload before the raw component state is passed through the existing VST3
preset loader. Discovery includes the Mac system/user Application Support
folders and the Documents user-patch folder. Length validation accepts factory
trailing padding but refuses truncated chunks and invalid XML extents. The
format follows Surge XT 1.3.4's own
[patch reader](https://github.com/surge-synthesizer/surge/blob/release_xt_1.3.4/src/common/SurgeSynthesizerIO.cpp)
and [chunk layout](https://github.com/surge-synthesizer/surge/blob/release_xt_1.3.4/src/common/SurgePatch.cpp).

The general button rule's specificity previously defeated selected-state
borders. Selected/on buttons now retain the same accent outline as hover,
without changing the existing hover treatment.

Built and installed `mac-sounds-2`. After Update library, the VM indexed 3,007
Surge presets and exposed Surge XT in Sounds' All plug-ins filter. Loaded a
Bass 3 entry and verified Surge's own editor changed from Demon Power to Bass
03 with different controls. Restored the pre-test rack afterwards. Verified
persistent selected outlines on Sounds/Zone and Plug-ins/VST3 pane/List with
the pointer elsewhere. VendorPresets tests cover identification, discovery,
truncated/invalid chunks and factory trailing padding; all passed.

## Apple Silicon: native build, installer and install (2026-12-24)

Built, packaged, installed and started inside macOS 27.2.1 (26B131) on arm64. That macOS ran in
a VM whose ARM processor is translated by software on an x86-64 PC (the arm-engine project), so
this proves the ARM code runs, **not** its speed or audio latency on a real Mac.

- Tools: AppleClang 21.0.0 (Command Line Tools 26.6, SDK 26.5) in `~/Developer` through
  `DEVELOPER_DIR`, CMake 4.5.1, Ninja 1.13.2, JUCE 8.0.7 juceaide built there. No Node: the web
  interface came prebuilt from Linux, from the same commit (`HOSTAGE_WEB_PREBUILT=1`).
- Clean Release build with 7 jobs: 228 s, no errors, 16 warnings (JUCE/VST3 SDK and deprecated calls).
- Two faults of the merge had to be fixed first: `discoverCtrl49Endpoints` had kept its old
  signature on the Mac (the app did not link), and `Link-Licenses.txt` and `Hardware instruments`
  lay in `Contents/MacOS`, where codesign refuses them. They are in `Contents/Resources` now.
- The five native tests pass. The real-VST smoke passes with the *installed* scanner and worker,
  the checkout moved away: Dexed 1.1.1, SuperWave P8 2.0.1, Surge XT, TDR Nova 2.2.3.
- `installer.sh` makes `HoSTage-0.1.4-macOS-Apple-Silicon.pkg`. Installed twice for the current
  user: with `installer -target CurrentUserHomeDirectory` over an older app, and through
  Apple's Installer window after removing the app. "For all users" was not tried.
- In the installed app: plug-in scan, Dexed loaded, its floating editor, notes from the on-screen
  keyboard present in the recorded output, rack saved, app reinstalled, rack back and playing.
- Not tried: MIDI hardware, the CTRL49, the sidebar editor, long sessions, the player/product
  export on the Mac, a downloaded (quarantined) installer, a real Apple Silicon Mac.
- Open: with access to Documents declined, HoSTage's scan reported Surge XT as failed; the same
  module passed the smoke from a shell. Not examined further.

```sh
source ~/Developer/hostage-tools/env.sh
bash tools/macos/bootstrap-tools.sh            # once
bash tools/macos/build.sh arm64                # or HOSTAGE_WEB_PREBUILT=1 with CE/web/dist-embed in place
bash tools/macos/package.sh build/hostage-macos-arm64 build/mac-arm64-1
bash tools/macos/installer.sh build/mac-arm64-1
```

The installer is not signed or notarized: after a download macOS will refuse it until the user
allows it in System Settings > Privacy & Security. A public release needs a Developer ID.

## Reference points

- [Apple: universal macOS binaries](https://developer.apple.com/documentation/apple-silicon/building-a-universal-macos-binary)
- [Apple: kqueue process-exit monitoring](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/kqueue.2.html)
- [Apple: CoreMIDI object properties](https://developer.apple.com/documentation/coremidi/midi-object-properties)
- [Apple: third-party library validation entitlement](https://developer.apple.com/documentation/bundleresources/entitlements/com.apple.security.cs.disable-library-validation)
- [Apple: Developer ID distribution](https://developer.apple.com/developer-id/)
