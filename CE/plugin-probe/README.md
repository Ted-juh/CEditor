# Panel Probe

## One Mac session for the player and HoSTage

Start with the [suite checklist](../../docs/mac-checklist.md) on `conspire`.
Follow the [HoSTage checklist](../hostage/docs/au-mac-checklist.md) for tools
and host checks. Stay on the integrated checkout and include its web build in
step 3. Then run the [QA-08 component check](#auv2-on-apple-silicon-first-draft)
below. Save the first compiler or host error for each build.

## The probe

Step 4 of the Modus Operandi plan. This experimental stereo effect passes audio through unchanged.
Automating Cutoff in a host sends MIDI CC 74 on channel 1. Each instance saves its own value (0–127).
The fixed 340 × 340 editor is a web view of our own (`CE/core/window`) and requires host timer support. It sends the latest knob
position per host flush or audio block. A drag is one gesture. Each key edit has its own gesture. A stopped host can store
edits immediately. MIDI goes out when processing resumes.

## Build and test

From the repository root with CMake 3.25 or newer and a C++20 compiler, run the following.
On Windows use a Visual Studio 2022 x64 Developer shell with Ninja on the path and install the
WebView2 Runtime. On Linux install pkg-config, GTK 3 with X11 support and WebKitGTK 4.1 development
packages. The editor embeds through X11. In a Wayland session it picks XWayland by itself, unless
the host has already started GTK on Wayland: then start the host with GDK_BACKEND=x11.
The macOS editor is enabled for baked panels.

```
cmake -S CE/plugin-probe -B build/probe -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/probe
ctest --test-dir build/probe --output-on-failure
```

The CLAP and VST3 bundles are in `build/probe/plugins`. Copy the complete VST3 folder.
On Linux a CLAP also needs `conspire-editor` and `conspire-editor-gtk.so` beside it (the VST3 and
LV2 bundles hold their own): the plug-in binary links no GTK, so that a GTK 2 host such as Ardour
can load it. The editor is the module, loaded in the host's process when it opens, or in a GTK 2
host the helper program, which shows the page in a process of its own and embeds it into the
host's window. `CONSPIRE_EDITOR_OUT_OF_PROCESS=1` makes every host use the helper.
The build is separate from the root project. It uses the sources under `CE/thirdparty` and
does not need to fetch SDKs. For development, `-DSDK_DIR=/path/to/sdks` overrides that directory.

The Plugin test drives the CLAP entry point in-process. It checks MIDI timing, stereo pass-through,
two instances, save and restore through short reads and writes, and retry after a full event queue.
It does not exercise a DAW. Some hosts ignore VST3 legacy MIDI CC output. Check routing in both formats.

On Linux with WebKitGTK 2.40 or newer the Window test embeds the actual editor in a GTK host.
It opens two instances, checks a timer on another thread cannot dispatch GTK events, drives the
dials through JavaScript, moves a view to a new parent, reopens it and checks recall.
Without DISPLAY this test skips. Run `xvfb-run -a ctest --test-dir build/probe --output-on-failure`
to exercise it on a headless machine. Run both validators with GUI checks enabled as described
in `docs/plugin-validation.md` before DAW testing.

## Editor page test

After installing the CE/web dependencies, run `node CE/plugin-probe/tests/EditorTest.mjs` from
the repository root. Set CHROMIUM_PATH to your browser executable if needed. This test supplies
mock native callbacks and checks two independent pages, parameter recall, pointer and keyboard
edits, and text input. A browser cannot verify shortcut handling inside a host.

## DAW checklist for the embedded build

Repeat for each supported format. Record the OS, host version, plugin commit, format and any
routing limitations with each result. Use a fresh project and a MIDI monitor downstream.

1. On Windows confirm WebView2 is installed. Record any blank view and check that the text field
   stays visible at 100% and 150% display scaling. Load two instances. Set Cutoff to 24 and 72 respectively. Check the host controls and each
   editor agree. Moving one knob should leave the other alone.
2. Record one drag in Touch mode and check it makes one continuous gesture. Play it back with
   the editor closed. Check for channel 1 CC 74, values
   0 through 127, and unchanged stereo audio. Reopen during playback and check the dial follows.
3. Stop playback, restore the two distinct settings, save, close the host and reload the project.
   Check both values before touching a knob.
4. In the text field, type letters, spaces and digits, then edit with arrows and Backspace.
   Check that transport and host shortcuts stay idle. Click the arrangement and check shortcuts resume.
5. Close and reopen each editor ten times. Check for blank views, stale values or lost input.
   On Windows try closing the host window before reopening the same view. Check that WebView2
   reappears and accepts input. Remove one instance while the other is playing and check the other.
6. While dragging, hide the editor or recall a preset with playback stopped. Confirm the host
   releases Touch mode and the next edit works. In VST3 also deactivate and reactivate mid-drag.
   Record whether automation resumes after releasing the mouse and starting a new drag.

## The VST3 adapter

The plug-in is written once, as CLAP (`src/Plugin.cpp`, entry `src/Entry.cpp`). `src/vst3` is our own
adapter that makes that CLAP entry a VST3, written on Steinberg's interface headers
(`CE/thirdparty/vst3sdk/pluginterfaces`) and nothing else of the SDK; `cmake/PanelPlugins.cmake`
builds both modules.

- One object is the component, the processor and the controller. The CLAP plug-in keeps its
  parameters, state and editor in one place, so a separate controller would only copy them.
- The class ID is a name-based (SHA-1) UUID of the CLAP id in a namespace of our own, laid out as
  INLINE_UID lays out four longs, so a project opens on every platform. **This changed the VST3
  class IDs of every export (beta break):** a VST3 exported before the adapter has a different ID
  from the same panel exported now, so a host opening an old project will not find the new export
  in its place. Keep the old exported binaries installed for existing projects, and use new exports
  in new ones. The CLAP, LV2 and AU identities did not change.
- Audio buses are the CLAP audio ports. The CLAP note ports are the event buses: MIDI CC, channel
  pressure and pitch bend come in through IMidiMapping as hidden parameters (16 channels × 130)
  and reach the plug-in as MIDI again; MIDI out leaves as note, poly-pressure, legacy-CC and SysEx
  events. A limit of IMidiMapping: each controller is a parameter queue of its own, so the host's
  wire order between different controllers at one sample offset is gone before the plug-in sees
  them. They reach it in the host's queue order (and within one controller in its points' order,
  repeats included), which for an NRPN (99, 98, 6, 38) at one offset is the order the host's queues
  happen to have. A host that sends the NRPN's messages at increasing offsets keeps them in order.
- Host automation arrives as CLAP parameter events at their sample offsets. The plug-in's own edits
  (gestures and values from the editor) go to the host on the main thread as beginEdit,
  performEdit and endEdit; while the host is not calling process(), the main thread flushes them.
  A flush the plug-in asks for stays pending until a block or the main thread serves it (the main
  thread waits until the host has been quiet for 100 ms), and the host's edit calls are made after
  the flush has let go of the audio thread, so a host may call process() from inside performEdit.
- The state is the CLAP plug-in's own bytes, unchanged, so the VST3 and the CLAP save the same.
- The editor is the CLAP gui in an IPlugView: HWND on Windows, NSView on macOS, an X11 window on
  Linux. Main-thread callbacks and CLAP timers run on a message-only window (Windows), the main
  queue and run loop (macOS), or the host's IRunLoop (Linux, from the host context or the editor's
  frame, with file descriptors too). A Linux host offering neither gets a thread of ours that stands
  in for the plug-in's main thread: it runs the plug-in's callbacks, timers and file descriptors,
  but never calls the host, which hears the plug-in's edits, restarts and dirty state when it next
  calls in on its own thread (saving or loading state, activating, opening the editor). The editor
  itself needs the host's run loop: without one, IPlugView::attached refuses with a line on stderr
  rather than show a window nothing updates.
- The process context becomes CLAP's transport (tempo, signature, beats, bar, loop, play and
  record). Latency and tail come from the CLAP extensions when the plug-in has them.

On Linux `tests/Vst3HostTest.cpp` is a small GTK host for the built VST3: automation to MIDI,
state, and with a display the editor on a GLib run loop, edited from its page.
`tests/Vst3FixtureTest.cpp` drives a CLAP fixture built with the adapter (`vst3-fixture`): a host
with no run loop (timer, pipe, an edit, the editor refused), an edit right after the last block
with none after it, and NRPN and repeated data entry through IMidiMapping.

## Third-party notices

Distribute THIRD_PARTY_NOTICES.txt with test builds. The SDK origins, versions and file selections
are recorded under each library's VENDORED.md.

## Baked player (step 12, in progress)

Give each product a permanent ID. Use the prepared export document so the
plug-in sees the parameters authored in the editor.

```sh
npm --prefix CE/web run build
node tools/scripts/prepare-export-panel.mjs saved.conspire baked.conspire
cmake -S CE/plugin-probe -B build/player -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCE_VST_PANEL_PATH="$PWD/baked.conspire" -DPANEL_NAME=Drive -DPANEL_ID=org.example.drive
cmake --build build/player --target PanelProbe_clap PanelProbe_vst3
```

The plug-in serves player.html and its assets from the binary through its web view (`CE/core/window`).
Set PANEL_WEB_DIST to use a different built web directory. The editor needs
host timer support. The plug-in stores parameter values by authored ID.

Raw bindings use MIDI units. For example, channel 3 CC 21 at 95 sends
B2 15 5F. The VST3 adapter converts a host position of 0.75 to 95.25
for a 0–127 parameter, so this also sends B2 15 5F. For a 0–1 parameter
the same position sends B2 15 01. Program change and channel pressure
use one data byte. RPN and NRPN support 7-bit and 14-bit data entry.

The build uses scripting and deviceprofile under PANEL_CORE_DIR (default CE/core).
Until both are available, CMake warns and builds direct MIDI bindings only.
PANEL_PROFILE_DIR defaults to CE/profiles/test. The build embeds the profiles
named by requiredProfiles and deviceSession.roleMappings. The host must service CLAP main-thread
callbacks for profile encoding and closed-window script changes. Changes to
one parameter are coalesced until that callback. MIDI leaves in a later audio
block. Script reads and writes currently cover exported parameter paths.

## Standalone

With the shared MIDI and device engines present, build the same prepared
panel as a desktop application on Windows or Linux:

```sh
cmake --build build/player --target PanelPlayer
```

The executable in the build's plugins directory opens the embedded player
in a window of our own (`CE/core/window`). The page lists the MIDI ports from cm::MidiSystem and uses the
same role mapping and connection behaviour as the editor's player. The
standalone routes device events directly through DeviceService. No DAW or
local web server is required. Use a virtual MIDI port when checking a panel
that sends startup requests.

## Export a panel from source

From the repository root, run
`node tools/scripts/export-panel-template.mjs my.conspire <guid> --out export-out`
with the panel's persistent GUID. The build needs Ninja, the SDKs above,
the web dependencies and the shared scripting, device profile and MIDI
sources. To use an existing configured build with external SDKs, set
`CONSPIRE_PLAYER_BUILD_DIR` to its directory. Use a separate directory for
each concurrent export.

This builds VST3, standalone and optionally CLAP and LV2. The VST3
adapter derives the class ID from the GUID-based CLAP identifier.
Reusing a GUID for a different panel will cause a collision. Compatibility
with legacy template IDs has not been verified. Passing an explicit
`--templates` selects the installed sidecar workflow.

## Build installed templates

Use a separate Ninja build directory with the same SDK and engine dependencies
as a source export, and build the player web assets first.

```sh
cmake -S CE/plugin-probe -B build/templates -G Ninja -DCMAKE_BUILD_TYPE=Release -DCONSPIRE_TEMPLATE_PLAYER=ON
cmake --build build/templates --target PanelProbe_clap PanelProbe_vst3 PanelLV2 PanelPlayer
node tools/scripts/export-panel-template.mjs prepared.conspire GUID --templates build/templates/plugins --out exports
```

Ship the four ConspireTemplate products in the installation's templates
directory. The last command only needs Node, the installed scripts and shared
identity helpers, the templates, the device profiles and a prepared export
document. Give it a writable output directory separate from source exports.
It prints a final EXPORT-RESULT line with absolute paths.

Move the whole VST3 bundle, LV2 bundle, CLAP folder or standalone folder. Each needs
panel.conspire, identity.json and profiles.json together, and on Linux the editor's
conspire-editor and conspire-editor-gtk.so beside the binary. The VST3 stores
these in Contents/Resources. The others read them beside the binary.
The source and installed paths derive the same plug-in IDs from the GUID.

## Script timers

When the editor is closed, each instance shares one host timer across its
named script timers. The shared TimerManager schedules onTimer events. The
host timer requests the plug-in's main-thread callback so script code stays
off the audio thread. If the host declines timer registration, a sleeping
thread requests that same callback. The effective resolution depends on
the host. The VST3 adapter keeps the period asked for (on Windows at least
10 ms, the shortest WM_TIMER); on Linux the host's IRunLoop runs it.

Opening the editor stops the native clock so the page handles its own
timers. On close, elapsed native intervals coalesce into one event per
due timer. Stopping the last timer releases the clock.

## Closed-editor panel and device scripts

The shared script runtime can enumerate named controls in document order,
including nested controls. Panel snapshots and restores use the values
exposed as host parameters. A control without an exported value can still
be enumerated, but its private page state is unavailable to the snapshot.

Scripts can call `ce.device.write(id, value, role)` for a writable parameter
in a bundled profile even if no panel control is bound to it. The default
role is mainSynth. The resulting CC or SysEx messages go to the plug-in's
MIDI output. A successful write means queued for the host, with no hardware
acknowledgement implied.

Standalone MIDI input needs the DeviceService event contract from #169
(36aeeac0 or later). The player forwards midiInputMessage and
sysexInputMessage from the service and leaves incomingMidiIngested as
the separate decoding report.

## Plug-in host transport

The audio thread publishes the latest host position, including the final
transport event within a block. The main thread samples it at roughly 30 Hz
during playback, with immediate callback requests for beat and state changes.
The page receives hostTransport while open. With the editor closed, panel
scripts can read tempo(), isPlaying() and transportInfo() and react to
onTransport, onBeat and onBar. Bar and beat are one-based using the panel’s
PPQ convention. A jump reports the destination without replaying skipped beats.
Delivery depends on host callbacks and is never sample-accurate.

## Host MIDI input

Exported plug-ins with the scripting engines expose one MIDI 1 input mapped
to mainSynth. The audio callback copies short messages and complete SysEx
packets into a per-instance queue. It drops a new packet if adding it would
exceed 512 messages or 128 KiB of queued MIDI bytes.

With the editor closed, the main thread applies the inbound script filter,
dispatches onMidiIn and routes CC, SysEx and decoded events to panel scripts.
Scripts can call `ce.midi.feed("B2 4A 01")` or pass a byte array to run one
message through the same filter and handlers synchronously. During that call,
nested feeds are ignored to prevent feedback loops.
The shared timer also releases deferred decoder events. With the editor open,
the page consumes the queue through midiInputMessage and sysexInputMessage.
Scripts can send a response in a later block. There is no automatic MIDI thru.

## DAW project recall

CLAP and VST3 save parameter values by authored ID, plus the instance's
panel and local script settings and the object returned by onDawSaveState.
An open page supplies its latest snapshot. With the editor closed, the native
runtime supplies it. Restore installs the settings before onDawRestoreState
and marks the session restored so the page can suppress a startup synth read.

The project state limit is 16 MiB. The format changed during development.
Earlier parameter-only snapshots cannot be loaded by this version.

## Script MIDI output

With the editor closed, sendCC, sendNRPN, sendMidi and sendSysex pass their
assembled MIDI 1 bytes through the native outbound script filters. A filter
can replace or suppress the send. Sends from inside an outbound filter are
ignored to prevent recursion. Page scripts use the page's own filters.

Each send can contain several packets, including RPN sequences, running status,
real-time bytes and complete SysEx. A malformed tail or insufficient space in
the 512-packet queue rejects the entire send before publication. The host may
consume the packets over several blocks. Direct automation and device profile
writes do not pass through these script filters.

## Device dump requests

With the editor closed, `requestDump("patch")` sends the request with ID
`patch` from the mainSynth profile using its variable defaults. Calling
`requestDump()` selects the first startup sync request. An unknown ID sends
nothing. Script-defined layouts retain priority. For complete incoming SysEx,
the shared profile decoder runs after `onSysexIn`. A match dispatches
`onDumpReceived` with the role, dump ID and values, then `onParameterReceived`
for each value. A request callback can match a different dump ID through
`response.dump` or `expectedDump`. Unmatched messages do not complete requests.
Before dump handlers run, decoded values update exported mainSynth controls
with a matching `deviceParameterId`. Scripts can read the new values with
`get()`. The player requests a host parameter rescan without transmitting
the values back to the synth. Pending automation takes precedence.

With the editor closed, `ce.device.applyDump({"filter.cutoff": 42})` fills
mapped controls immediately without firing dump handlers. Passing a complete
SysEx byte array or hex string instead uses the mainSynth profile decoder
and dispatches the same dump and parameter events as a matching device reply.
It skips raw MIDI handlers. Nested raw applyDump calls are ignored.

Closed-editor scripts can list profile IDs with `ce.device.requests(role)`
and `ce.device.recipes(role)`. Both default to mainSynth. The script bridge
also reads dump IDs for validation and supplies the profile layout to
verification scripts. The default request callback wait covers the profile's
timeout for all configured attempts plus 500 ms, with a 3 second minimum.
This adjusts the callback deadline only. The player sends the request once.

## Profile parameter discovery

With the editor closed, `ce.device.parameter("filter.cutoff", role)` looks up
an exact ID. `ce.device.parameters({group: "filter", access: "writable"})`
lists matching definitions in profile order. The optional role defaults to
mainSynth. The query matches part of the name or ID. Group, type and query
ignore ASCII case. Access accepts `writable`, `readonly` or `realtimeWarning`.
A positive integer limit caps the filtered profile list. The shared script
bridge merges script-defined parameters after profile filtering.

## Device values

With the editor closed, `ce.device.read("filter.cutoff", role)` returns the
last value decoded from a profile dump or successfully queued by a profile
write. A queued write does not confirm hardware acceptance. Reads send no
MIDI. Each player instance keeps separate values for each role in memory.
The default role is mainSynth. Dump handlers can read the new values immediately.

An unseen parameter has no value. Control defaults, DAW recall and applying
a decoded map directly to the controls do not populate this cache.

## Device settings

Closed-editor scripts can read `ce.device.variables(role)` and
`ce.device.timing(role)`. A saved role mapping overrides the embedded
defaults when the profile IDs match. `ce.device.coverage(feature, role)`
returns the profile's own value for a feature, ignoring ASCII case.
Omit the feature to read the full coverage object.

`ce.device.setVariable(name, value, role)` and
`ce.device.setTiming(name, ms, role)` change the native instance in memory.
They leave the exported files unchanged. Profile messages use the updated
variables. The native plugin queue applies each role's
`minDelayBetweenMessagesMs` to profile writes and requests. The gap starts
when the host accepts a packet. The next packet for that role waits until
the first audio block at or after the deadline. The queue preserves order,
so later packets also wait behind a delayed packet. Direct script MIDI has
no gap of its own. A rejected packet stays queued for the next block.

## Presets with the editor closed

`ce.device.recallPreset(slot, {role: "mainSynth"})` uses the profile's
`pc`, `bankPc` or `sysex` action. Slots are zero-based across the device. The player
queues Bank Select MSB and LSB when configured for bankPc, then Program
Change. Slots outside the declared banks fail without sending MIDI.

SysEx recall expands profile variables plus `$slot`, `$program`, `$bank`
(the zero-based index in the profile), `$bankMsb` and `$bankLsb`. The
`$slot` byte is capped at 127. A checksum can specify inclusive `from`
and `to` template tokens. The default range starts after `$deviceId`
(or F0) and ends before `$checksum`. Invalid framing, unsupported checksums
and empty ranges fail before the player queues a message.

`ce.device.preset(role)` starts at slot -1. A queued recall sets the source
to `panel`. An incoming Program Change sets it to `device` for mainSynth.
The player uses accompanying Bank Select values to match a profile bank.
Without Bank Select it treats the program number as the slot. Scripts get
`onPresetChange` when the slot or source changes. A panel selection records
what was queued, without waiting for hardware confirmation.

## Profile identity and connection status

With the editor closed, `ce.device.profile(role)` describes the profile
embedded for that role. The role defaults to mainSynth. A missing role
returns no profile. Scripts can read the ID, name, manufacturer, family,
version, status and trust. The MIDI input and destination labels come from
a saved mapping only when its profile ID matches the embedded profile.

The DAW controls MIDI routing. The plugin reports `state: "unknown"` and
`connected: false` because saved port names cannot confirm a live device.

## Script routing in the plugin

The plugin sends MIDI on host output 0. The DAW chooses the physical
destination. `ce.midi.route(role, fn)` preserves the requested role for
diagnostics and leaves the MIDI channel unchanged. Nested calls restore
the enclosing role even if the callback throws. The native player writes
non-default route names, rejected sends and script logs to standard error.

## Standalone settings

The standalone player saves exported parameter changes and the panel and
local script stores in a JSON file per export ID. On Linux the directory is
`$XDG_CONFIG_HOME/CONspire/Player` (default `~/.config/CONspire/Player`).
On Windows it is `%APPDATA%\CONspire\Player`. The player batches changes
for 250 ms and flushes pending changes on normal shutdown. Concurrent
copies of the same export share a file and the last save wins.

Script storage loads before panel startup. Saved controls are seeded after
the page requests parameter sync, using matching exported parameter IDs.
The files beside the executable stay unchanged.

After a successful hardware mapping the standalone remembers the output
by device, port and display names for that role and profile. On restart it
waits for one matching output, including a late connection. If the output is
missing or ambiguous, choose **Use another output…** in the waiting bar
to connect to a listed device. The player remembers the replacement only
after a successful mapping. Identical device names may require choosing
again on restart. First launch still uses automatic selection. Standalone input
pairing checks the client name and prefers an exact port identity, then
an exact display name, then a partial name match. If more than one input
matches equally well, the output stays usable without an input.

If the selected standalone output disappears or another device takes its
handle, the player releases the output and paired input and cancels any
pending startup read. It waits for the original identity to return or
for a replacement selection. A device with identical native names cannot
be distinguished from the original by name alone.

Unrelated device notifications leave an accepted standalone MIDI pairing
open. The player compares both handles and native identities before
requesting another mapping. A changed input still requires the shared
device service to update the mapping.

If the initial MIDI mapping fails, the standalone shows the device name
and driver error. Release a busy port in the other application and press
**Retry**, or choose a different available output. The player waits for
confirmation before scheduling the startup read. Failed opens do not
replace saved output settings or trigger a loop of automatic retries.

When an input appears late and is busy, **Retry input** retries the
pairing without interrupting output. This requires the shared service
change in #171 (c1e87cc9).

## LV2 player

Install the whole exported .lv2 folder in the host's LV2 search path.
The module exports the DSP and UI entry points together. Its URI is
`urn:conspire:` followed by the GUID-derived player ID. Control symbols
encode parameter IDs in UTF-8 hex, independent of their display names.

The source build runs tools/scripts/lib/lv2.mjs after linking PanelLV2.
The installed exporter runs the same writer when the template receives
its panel. Neither path loads the module to generate Turtle. The generic
ConspireTemplate.lv2 folder itself has no identity and is not installable.

Ports 0–3 pass stereo audio through, 4–5 carry MIDI Atom sequences and
controls start at 6. Hosts must supply URID mapping. The editor requires
in-process instance access. GTK3 hosts can use the native GTK widget.
X11 and Windows hosts need parent embedding and the UI idle interface.
The LV2 State interface stores panel and local script settings and DAW
hook data as a portable UTF-8 JSON string under
`urn:conspire:player:scriptSession`. The host saves control ports separately.
An empty state restores the initial script session.

Input port 4 also accepts LV2 time:Position objects alongside MIDI. The
player tracks speed, tempo, meter and musical position between updates.
For beat and bar events supply time:beat or time:bar and time:barBeat
with time:beatsPerBar. The latter assumes a constant meter when deriving
the global beat number. Frame-only seeks do not establish musical time.
PanelHost receives the latest position per block.

With the UI closed, an instance worker dispatches script callbacks off
the audio thread. MIDI from these scripts reaches a subsequent processing
block. Opening the editor returns dispatch to the UI idle loop.

## AUv2 on Apple silicon (first draft)

Use the integrated checkout with the shared player engines, the SDKs listed above,
Xcode command-line tools, CMake, Ninja and Node. From the repository root,
with CE/web dependencies installed, build a separate test component for QA-08.
The example uses the test GUID `qa08` and manufacturer `MdOp`.

```sh
mkdir -p build/au-test
node tools/scripts/prepare-export-panel.mjs CE/qa/QA-08-export.conspire "$PWD/build/au-test/panel.conspire"
cmake -S CE/plugin-probe -B build/au-test -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCE_VST_PANEL_PATH="$PWD/build/au-test/panel.conspire" -DPANEL_REQUIRE_ENGINES=ON \
  -DPANEL_NAME=QA08 -DPANEL_ID=org.conspire.panel.71613038 \
  -DPANEL_AU_SUBTYPE=E5rD -DPANEL_AU_MANUFACTURER=MdOp
cmake --build build/au-test --target PanelAU
codesign --verify --strict build/au-test/plugins/QA08.component
```

1. Quit the host. Copy the whole QA08.component into
   `~/Library/Audio/Plug-Ins/Components/`. Keep any existing copy backed up outside that folder.
2. Run `auval -v aumu E5rD MdOp`. If it is missing, log out and back in and retry.
   Save the first failing section and the macOS version.
3. If validation permits, open Logic or GarageBand, add a software instrument track
   and choose Modus Operandi → QA08. Play a few MIDI notes.
   This external-device panel produces silent stereo audio.
4. Check that the custom panel appears. Change a toggle and Cutoff, then switch
   to the generic controls and confirm the same values. Change Cutoff there and
   reopen the custom panel. Check that it follows. Save and reopen the project.
   Check that both values return and that a second fresh instance keeps its defaults.

The source exporter accepts an explicit `formats: ['au']` on macOS and prints the
matching auval command at link time. This draft covers registration, short MIDI input
and rendering, immediate host parameter changes, project state and the Cocoa panel.
For a timing check, send two immediate parameter events with different sample
offsets before a render. The player orders these with short MIDI events, preserving
arrival order at equal offsets. A shorter render carries remaining events forward.
The queue holds 1,024 events per instance. Ramp scheduling is unsupported.
Full validation has yet to run on a Mac.
