# Checking HoSTage on macOS

Start with [HoSTage's build file](../CE/hostage/CMakeLists.txt) and the
[Audio Unit checklist](../CE/hostage/docs/au-mac-checklist.md). The worker
uses Apple frameworks to host Audio Units. Use a native Mac build for each
architecture you intend to distribute.

## Desktop checks

1. Record the macOS version, SDK, CPU architecture and plug-in versions.
   Check that the app, scanner, worker and plug-in support the target CPU.
2. Launch away from the checkout. Scan a known instrument and an effect.
   Confirm the worker opens each editor, survives repeated close and reopen,
   and exits when the host quits. Check focus and resizing on a second display.
3. Save a rack with a preset, reload and verify the sound and controls.
   Exercise the Audio Unit's own editor and the generic view where available.
4. Check audio device changes, MIDI disconnect and reconnect, and timing under
   load on physical hardware. VM timing is unsuitable for latency claims.
5. Test the installed copy from a fresh user account. Check signatures on the
   nested binaries, resources, Gatekeeper, upgrade and removal before release.

## Earlier preview evidence

The November 2026 Intel VM preview ran Dexed 1.1.1 and Surge XT 1.3.4 with
TDR Nova 2.2.3 as an insert. The December 24 translated arm64 VM installed
the preview twice and exercised the installed scanner and worker away from
the checkout. That run exposed a CTRL49 signature mismatch and resources
placed in Contents/MacOS that prevented signing. Keep data in Contents/Resources.

Those runs predate the current worker. Repeat the checks on this build.
The [original preview log](https://github.com/Ted-juh/CEditor/blob/ae630da17d04efb83505abe8b0e13477d0f55ab1/docs/hostage-macos.md)
records the VM setup, earlier packaging commands and detailed results.
