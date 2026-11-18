# HoSTage handover implementation

Working baseline: Ubuntu preview 46, Git revision `37e60168`. Build and test through the shared HoSTage targets. Package the combined Ubuntu preview once, after integration. The installed copy and the owner's active rack are separate from development tests.

| Batch | Scope | State |
| --- | --- | --- |
| 1 | Rack history, processor loads and editor visits | In progress |
| 2 | Command catalogue and shared screen colours | Shared Stage Lock list integrated |
| 3 | Rack drag/drop, multi-part editing and note diagnostics | Keyboard splits and layers, row insertion, duplication, chain transfers, file drops, multi-part effects, cost, gain matching, MIDI diagnoses and dock pin implemented; integration checks in progress |
| 4 | Chain, Layers and Controller workspaces | Combined Chain dock and five additional arp walks implemented; motion controls started |
| 5 | Palette, learn-by-moving workflows and sound discovery | Initial Ctrl+K palette, drag-to-modulate, Mark and compare, macro learning, reference-recording search, range capture and layer thresholds by playing implemented. Further Build workflows remain. |
| 6 | Skins, custom pages and command sequences | Appearance drawer, program and Stage selectors and shared controller palettes implemented; full theme coverage and authoring remain |
| 7 | Audio/MIDI configuration, monitoring and recovery | Named input, output and MIDI mappings, learn by playing, output identification, desktop and CTRL49 line checks, software device recovery, JACK support and measured round trip implemented. Physical interface validation remains |
| 8 | Live input parts, output routing and effects | Mono/stereo input parts, trim, pre-trim meters, mute on load, insert MIDI source, failure policy, temporary Solo, pre/post sends and auxiliary monitor-return routing implemented |
| 9 | Shows, backing files, rehearsal and practice | Practice reader, track assignment, trainer and CTRL49 page implemented. Show and backing-file work remains. |
| 10 | Hardware panels, remote control and synchronisation | Pending |
| 11 | Platform releases, later mixing desk and integration | Pending |

## Decisions for the owner

- Custom page destination: the design leaves open whether an authored page appears on the controller, on the computer, or both. Keep the target bindings independent of that decision.
- Split edge case: when a proposed split would take every key from an existing part, the preview refuses that drop and offers a layer. Decide later whether a fully covered part should instead become inactive.
- Final platform validation requires the matching operating system and audio devices. Record each build and hardware observation separately.

## Verification

The isolated preview 46 service-suite build reproduced 27 failures, with the same assertion messages as the initial history run. They concern existing controller navigation, page counts and gestures. The focused rack-history suite exercises history jumps, plug-in load undo/redo, changed and unchanged editor visits, asynchronous restore, Stage Lock and memory limits.

The complete service suite after the instrument history changes reproduced exactly those 27 baseline failures. The palette and shared stage-permissions checks pass, including numeric limits, selected part, locked commands and setlist selection. The web bundle builds. The palette queries Sounds independently of the dock. Remaining command families need integration.

The full native suite including effect-preset insertion undo/redo again matched the 27 baseline assertions. The focused multi-part test verifies both zones change and are restored together. The real Chromium workspace check passes, including Ctrl+K, command recall and header widths. Rack row static checks pass except for an existing stylesheet thumb-width assertion (the stylesheet is unchanged).

Audio & MIDI now exposes driver, output, supported rate and buffer, and a separate input when the driver supports one. Standalone audio preferences live in the local data directory. Buffer duration is shown in milliseconds. Connection mapping remains open. Physical audio confirmation is reserved for the combined install.


The native tests confirm that a split returns the original zones in one Undo, that duplicate parts have independent processors, that a moved insert retains its processor, and that invalid SysEx preserves the original patch. The performance-engine tests compare all five new arpeggiator walks against emitted MIDI note sequences. The workspace browser check exercises the combined Chain dock. Physical timing, new theme colours and OS drop gestures still need verification with the combined installer.

The audio graph tests exercise live mono and stereo inputs at known signal levels, pre-trim metering while muted, insert processing, Stage Lock emergency mute and muted recall. The loopback detector measures simulated cable returns with delays of 7, 64 and 1,733 samples and rejects unrelated transients. The latency of a physical interface is still unmeasured. The VST3 wrapper now declares an optional mono/stereo input. DAW host routing still needs a plug-in integration check.

Practice imports MIDI and both plain and compressed MusicXML. Native fixtures cover chord timing, staff assignments, repeats, fingering, MIDI tempo, wait-mode accompaniment, stop, scoring and saved song settings. The real Chromium workspace opens Practice and displays the playable keyboard and track roles. A four-channel graph test confirms that the count-in is silent on both main channels and reaches the chosen auxiliary stereo pair. No physical click-output check or comparison with notation-vendor exports has been run. The full service run during Practice development reported 23 failures, all reproduced on the preview 46 baseline.

The four-output graph test confirms that a pre-fader monitor remains audible when the PA part fader is down, mute closes that send and a post-fader send follows the fader. Older shows reopen with Solo cleared. The Stage banner clears all solos in one operation. The rack graph, rack model, Chromium Stage and Build checks pass.

Headphone Listen works before the strip fader on parts, buses, returns and master. Tests confirm that a muted part reaches only the reserved headphone pair, the other monitor audio dims by 12 dB during Listen, and its level returns afterwards. Each output pair now has its own saved trim, stereo-linked sample-peak limiter and post-limiter meter. The overloaded auxiliary-output test measures more than 4.9 dB of gain reduction with the main output unchanged. These are offline graph checks. Physical interface routing and light/display behaviour still need the combined preview.

Hardware MIDI output recovery now tries the stored ID, then a unique device name. Duplicate names leave the part silent and show a mapping prompt in its hardware settings. Three native service checks cover all three outcomes. Temporarily reducing the rack output count retains auxiliary part assignments without rerouting a part to the PA. The four-channel graph test verifies silence and reconnection when that pair returns. Named input/output connections, interface maps and the guided line check remain open.

Batch 7 now includes named live inputs and hardware returns. New portable rack documents store the logical input name, while the local input map stores the physical channel for each driver and input device. Missing mappings stay silent. The opt-in mapper supports manual selection and learning by playing. Learning probes available channels, skips channels used by other connections, and restores the previous audio setup. Tests cover interface-specific mappings, stereo width, silent unresolved routes and the actual graph signal. The Chromium check opens the mapping panel, changes a connection name and confirms that the rack reflects an explicit unmapping. Output and MIDI maps, guided line check and interface-disconnect behaviour still need integration.

Named stereo outputs now follow the current interface map. The rack model keeps names and the local map keeps physical pair numbers. In four-channel graph tests the PA moves to its assigned pair, an unresolved monitor stays silent, and an unresolved main falls back to outputs 1/2. Tests also verify that the count-in and headphone Listen cannot use a remapped PA and that the output-identification tone is confined to its requested pair.

Hardware parts now carry a logical MIDI connection in portable shows. Physical IDs and names live in the local MIDI map. Playing a synth can distinguish duplicate names when its duplex port exposes the same ID in both directions. If the input and output identifiers differ and the names collide, the mapper reports which input was heard and lets the owner choose the output. Native tests exercise these paths and explicit unmapping.

The pre-show Line check is shared by Audio & MIDI and the CTRL49 D3 page. Inputs pass on clean signal and retain clips until retried. MIDI is checked against the incoming endpoint. An output passes when the user confirms its ident was heard. Skipping, rechecking and manually opening the mapper leave the routing and mix intact. Native tests, the CTRL49 Lua renderer test and the Chromium workspace test cover this flow; physical hardware verification is pending.

The Linux standalone build now compiles JUCE's JACK driver using the JACK development headers. The built executable contains the JACK client entry points and loads the client library at runtime. Audio & MIDI omits JACK if no client library can be opened. This machine has no system JACK runtime or running JACK server, so audio playback through that backend remains unverified. ALSA remains available.

Standalone interface recovery now gates new audio streams until the requested interface is confirmed, waits for the original device, and runs the real rack graph against a silent clock while waiting. Recovery mutes live inputs and hardware audio returns before admitting the device. The simulated stream tests reject a replacement output, gate a returning output until admission and send a hardware note-on and note-off through the silent graph while its sample position advances. Real M-Track unplug/replug remains unverified. Audio & MIDI also shows driver descriptions, known MIDI disable times and measured round-trip plus insert latency for live inputs.

The Params dock, Chain output controls, MIDI module Amount and part mixer strips now create native Matrix routes by dragging a source onto a control. Depth starts at +25%. Dragging the depth handle through zero inverts the route, and double-clicking removes it. A Chromium test drops mod wheel and velocity onto the same cutoff, adjusts one to negative depth and removes each independently. The production web bundle builds. The physical controller and installed application were left available during these checks.

Hold to compare now uses an explicit Mark on each loaded instrument. Holding the dock button or backtick auditions its marked processor state and lists changed parameters. Releasing restores the working state. Rack captures taken while comparing keep the working sound, including captures used by history. Native tests exercise cutoff recall, replacement, capture during a hold, independent parts, unchanged undo depth and an armed parameter-learn slot. The production web bundle and Ubuntu standalone build pass. The complete service run still has 23 failures from the preview 46 baseline. Physical listening with TyrellN6 remains for the combined installer.

Params now learns a macro from movements on multiple instruments and effects. The banner lists the captured controls and their start and end values, and Params outlines captured rows. Done creates one named, assignable macro. Cancel restores the starting values. A native test uses two instances of the same synth, moves the same parameter ID through the dock and plug-in editor, and checks both macro endpoints, including a reversed range. A mapped controller slot drives a second part's pan during the cancellation test. The browser check verifies the learning banner, detected cutoff and restoration on Cancel. The full native suite's 23 failures match known baseline assertions.

Sounds now accepts an audio file by drop or file chooser. The waveform lets the player mark an excerpt and place its release. The native engine compares brightness, attack, tail, width and noisiness against available, measured instrument presets. It leaves velocity response out of the score. The owner can play the excerpt followed by a candidate through the current part's audio route, then load a choice explicitly. The selected stretch is limited to 12 seconds. Tests cover decoding a WAV in Chromium, marking the interval, native matches, independent stereo playback, cancellation before the first audio block, and listening to the candidate after the excerpt. Ubuntu hardware listening remains for the combined build.

Show the range now samples a live page slot or individual macro target twice. The range prompt remains visible while moving between Build workspaces. A lower second value reverses the binding. The numeric controls remain available. Set by playing uses the last note attack to choose a member’s velocity or key minimum and keeps the crossfade width. Native tests verify reversed page endpoints and that updating one macro target leaves the other intact. Chromium checks cover the range prompt and repeated notes, switching from velocity to key, and preserving the fade.
