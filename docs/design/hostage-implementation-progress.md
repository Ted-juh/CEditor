# HoSTage handover implementation

Working baseline: Ubuntu preview 46, Git revision `37e60168`. Build and test through the shared HoSTage targets. Package the combined Ubuntu preview once, after integration. The installed copy and the owner's active rack are separate from development tests.

| Batch | Scope | State |
| --- | --- | --- |
| 1 | Rack history, processor loads and editor visits | In progress |
| 2 | Command catalogue and shared screen colours | Shared Stage Lock list integrated |
| 3 | Rack drag/drop, multi-part editing and note diagnostics | Pending |
| 4 | Chain, Layers and Controller workspaces | Pending |
| 5 | Palette, learn-by-moving workflows and sound discovery | Initial Ctrl+K palette integrated |
| 6 | Skins, custom pages and command sequences | Pending |
| 7 | Audio/MIDI configuration, monitoring and recovery | Pending |
| 8 | Live input parts, output routing and effects | Pending |
| 9 | Shows, backing files, rehearsal and practice | Pending |
| 10 | Hardware panels, remote control and synchronisation | Pending |
| 11 | Platform releases, later mixing desk and integration | Pending |

## Decisions for the owner

- Custom page destination: the design leaves open whether an authored page appears on the controller, on the computer, or both. Keep the target bindings independent of that decision.
- Final platform validation requires the matching operating system and audio devices. Record each build and hardware observation separately.

## Verification

The isolated preview 46 service-suite build reproduced 27 failures, with the same assertion messages as the initial history run. They concern existing controller navigation, page counts and gestures. The focused rack-history suite exercises history jumps, plug-in load undo/redo, changed and unchanged editor visits, asynchronous restore, Stage Lock and memory limits.

The complete service suite after the instrument history changes reproduced exactly those 27 baseline failures. The palette and shared stage-permissions checks pass, including numeric limits, selected part, locked commands and setlist selection. The web bundle builds. Effect-load history, whole-library palette queries and the remaining command families still need integration.
