# Step 8.3 — one MIDI monitor list

**Recommendation.** Share the list and its tools. Each program keeps its own data source, controls and pause behavior. Use CONspire’s existing device role and session profile for incoming names. A second profile picker there could disagree with the panel.

## Today

| | INFOrmant (#112) | CONspire (#91) |
|---|---|---|
| Source | libremidi input batches through PageDelivery and the page bridge. midiDescribe.js appends up to 5,000 rows, newest last. | The C++ engine replaces a 500-event log. MidiMonitorTab.svelte reconciles keys, shows newest first and renders only visible rows plus a margin. |
| Rows | Time, input, channel, kind, detail, chosen profile’s parameter and value, bytes with truncation marked. Counts dropped messages. | Time, in/out, device role, type, meaning, hex and status. Highlights failures and reports unsent edits. |
| Filters | Find words or bytes. Clock and active sensing switches affect capture. | Direction, device, type, failures only and text. |
| Watching | Follows the bottom until scrolled away. Pause counts and discards arrivals. Clear resets the local list and counters. No copy or learn. | No follow switch. Pause freezes a snapshot while capture continues. Clear empties engine and view. Copy includes all filtered rows. Drag learn chips onto controls to bind parameters or raw messages. |

## Share

- One Svelte list and a pure JS module for row conversion, filters, copy text and the visible range. Keep stable source keys, original timestamps, order and a follow edge per source. Copy the filtered list even when only a few rows are on screen.
- Decode once in arrival order per input or role, before filtering or sorting. Never replay a replaced log through a live NRPN reader. Preserve existing meanings, mark ambiguity and skip partial SysEx. Reset readers on source changes.
- INFOrmant gains virtual scrolling and copy. Keep input/API selection, profile files, capture switches and loss counts there. Hide direction until it sends.
- CONspire gains parameter names alongside engine status. Keep learn, preview errors, refresh and native clear in the lazy MIDI tab loaded by DisplayPanel.svelte. The shared module imports neither program’s stores.

Wait for #91, #92 and #112 to land. Then check both sources with a burst, pause/resume, scroll, filtered copy, clear, a split NRPN and two inputs on the same channel.
