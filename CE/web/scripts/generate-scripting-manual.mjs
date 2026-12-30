// generate-scripting-manual.mjs — emit the user-facing scripting manual.
//
// panelApi.js is the single source of truth for the panel API (it already drives the
// picker, validation, and the host bindings); this script projects the same data into
// one readable markdown page, so the reference half of the manual can never drift from what
// the editor shows. The freshness test (test/scriptingManual.test.js) fails when the
// committed page is stale.
//
// THE PAGE IS A MANUAL, NOT A DUMP. Customers said the old page read like a specification: it
// opened on runtimes and toolchains, talked about "Phase 1b" and "the DPD", headed every entry with
// a spelling the examples underneath did not use, and promised availability badges the data never
// produced. So it is two parts. Part 1 is written prose — what a script is, when it runs, how it
// talks to the synth — in the words a musician uses. Part 2 is the generated reference, filed by
// module under the names the picker inserts (`ce.midi.sendCC`), with each member's option table
// and a plain note where it only works with the panel window open.
//
// The prose lives here rather than in a separate hand-written file because it quotes the data —
// the language table, the accessor table, the module groups — and a second file would let the two
// disagree.
//
// Output: docs/scripting-manual.md (repo root). Regenerate: `npm run docs:manual`.

import { writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { resolve, dirname } from 'node:path';
import {
  SCRIPT_LANGUAGES, SELF, VALUE_ACCESSORS,
  LIFECYCLE_HOOKS, CONTROL_EVENTS, PANEL_EVENTS, TIME_EVENTS, DEVICE_EVENTS, COMPONENT_EVENTS,
  MODULE_GROUPS, COMPONENT_GROUPS, moduleById, membersByModule, memberPath, memberRuntime,
  namespacedSnippet, RUNTIME_ANY, RUNTIME_WEBVIEW, RUNTIME_PLAYER, paramTypeLine,
} from '../src/CE_Application/scripting/panelApi.js';
import { COMPONENT_FAMILIES } from '../src/CE_Application/scripting/componentVerbs.js';
// The canonical handler in every language — REAL, toolchain-validated source (the fixture
// behind `npm run test:script-exports`), so the cross-language appendix can never drift.
import { SOURCES, CTX_LANGUAGES } from './script-export-corpus.mjs';

export const OUT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../docs/scripting-manual.md');

/* ------------------------------------------------------------------ hand-written data */
// Each of these is checked against the data it describes and throws when they disagree, so adding
// a language or a module without saying a word about it here fails the generator rather than
// leaving a silent hole in the page.

/** Where each language runs, in plain words. */
const LANGUAGE_NOTES = {
  lua: { editor: 'Yes', plugin: 'Yes', note: 'Small and quick. A good first choice.' },
  javascript: { editor: 'Yes', plugin: 'Yes', note: 'A good first choice if you already know it.' },
  typescript: { editor: 'Yes', plugin: 'Yes', note: 'JavaScript with types. Converted to JavaScript when you export.' },
  python: { editor: 'Yes', plugin: 'Yes', note: 'The export includes a Python interpreter when a script needs one, which makes the plugin larger.' },
  cpp: { editor: 'Yes, a large part of the language', plugin: 'Yes, compiled — the core commands only', note: 'See [Appendix B](#appendix-b-c-c-and-java).' },
  csharp: { editor: 'Yes, a large part of the language', plugin: 'Yes, compiled — the core commands only', note: 'See [Appendix B](#appendix-b-c-c-and-java).' },
  java: { editor: 'Yes, a large part of the language', plugin: 'Yes, compiled — the core commands only', note: 'See [Appendix B](#appendix-b-c-c-and-java).' },
};

/** One paragraph per module, introducing the chapter in Part 2. */
const MODULE_INTROS = {
  'ce.core': 'The commands nearly every script uses: reading and changing values, deciding whether a change is sent to the synth, listening for events, and printing to the script console. These are always available and are written without a `ce.` prefix: `set(…)`, `get(…)`, `on(…)`, `log(…)`. Three are the exception, because their short names would clash with words the languages already use: `ce.core.action`, `ce.core.warn` and `ce.core.error`, also known as `defineAction`, `logWarn` and `logError`.',
  'ce.midi': 'Sending MIDI yourself, and catching MIDI on its way in or out. Most panels do not need these, because a control bound to a synth parameter sends its own MIDI. Reach for them for messages the device profile does not cover: notes, program changes, clock, hand-built SysEx. Channels are always counted 1 to 16. The last part of this chapter is a set of helper functions for packing values into SysEx bytes.\n\n'
    + 'Every send command reads its numbers the same way. A channel, controller or note outside its range, or anything that is not a number, is refused with a message and nothing is sent. A value past the end of its range is sent as the nearest end, and the first time a warning says so. Text that is a number is read as one, and a fraction is rounded.',
  'ce.device': 'Working with the synth through its device profile — the description of the synth\'s parameters, messages and dumps that you build in Interrogator (device profiles). With a profile you work in parameter names and real values, and the profile turns them into MIDI. These commands ask the synth for its settings, recall presets, read and change parameters by name, and describe a synth from a script when it has no profile. `role` picks which device to talk to when a panel uses more than one; it defaults to "mainSynth".',
  'ce.music': 'Helper functions for notes and harmony: note names and numbers, scales, chords, keeping a note in key, and building arpeggios. They only calculate — nothing is sent anywhere.',
  'ce.time': 'Timers, and the musical clock. A timer runs your code later or repeatedly; the musical commands read the tempo and the song position, convert between beats and milliseconds, and help you step a sequence in time. Musical timing here is accurate to about a thirtieth of a second: right for lights, displays and stepping patterns, not for timing audio.\n\n'
    + '- Beats are quarter notes; bars and beats count from 1, as musicians do.\n'
    + '- A required value that is left out: rejected with a console error.\n'
    + '- A number outside its range: the nearest end, with a console warning, the first time only.\n'
    + '- A number that is not one: the fallback in its row, with a console warning, the first time only.\n'
    + '- Number arguments also accept text that is a number, such as "500"; a timer\'s interval or delay does not.',
  'ce.format': 'A value written as the text a person reads, and typed text read back as a value. Each command gives the same text in every language and on every computer: rounding is half away from zero, the decimal point is always a point, and a missing value is "--", never 0. The text is plain ASCII by default, because LCD fonts have no minus sign, infinity or sharp sign; `unicode = true` gives the typographic forms for a label in a normal font.\n\n'
    + 'Most commands take the same options: `decimals`, `digits` (significant digits, 3 by default), `sign` ("always" for a plus too), `unit` (false for none, or a unit of your own), `space`, `width`, `placeholder` and `unicode`. A command lists the ones it takes, and an option it does not take refuses the call with a console line naming it.\n\n'
    + '```lua\n'
    + '-- Lua: a 16-character LCD line, a label on the left and the value on the right\n'
    + 'ce.components.lcd.text("Display", 1, ce.format.line("Cutoff", ce.format.hz(cutoffHz, { space = false }), 16))\n'
    + '```',
  'ce.osc': 'Open Sound Control lets a panel talk to a tablet running TouchOSC or Lemur, to Max or Pure Data, to a DAW or a lighting desk. A message is an address, such as `/fader/1`, and its values.\n\n'
    + 'Nothing opens until asked: `listen` opens a port, on this computer only unless `network` is on, and the network is used only after the user says yes, once for the panel. `on` runs a function for the messages to an address, with OSC\'s wildcards; `oscIn` is raised for every one. `send` and `bundle` send, to a name `target` gave, to `"host:port"`, or back to a message\'s `from`. Every common OSC type is read and written, both ways; a number goes out as a decimal unless `types` says otherwise.\n\n'
    + 'A change a message makes is from `"osc"`, as `origin()` says, so a panel can send its values to the tablet without sending a tablet\'s own move back to it.\n\n'
    + '```lua\n'
    + '-- Lua: eight faders on a tablet move the eight sliders on the panel\n'
    + 'function onPanelReady()\n'
    + '  ce.osc.listen({ port = 8000, network = true })\n'
    + '  ce.osc.on("/fader/[1-8]", function(msg)\n'
    + '    local n = tonumber(msg.address:match("(%d)$"))\n'
    + '    set("Slider" .. n .. ".value", msg.args[1] * 127)\n'
    + '  end)\n'
    + 'end\n'
    + '```',
  'ce.daw': 'For a panel exported as a plug-in: what the DAW is, its parameters and programs, and the changes a script may make to what the DAW sees. In the editor there is no DAW; the questions that need one answer nothing, and `parameters` gives the list the next export would bake, so a panel can be tested.\n\n'
    + 'A DAW keys automation by a parameter\'s id and its place in the list, so the list is fixed at export. A script can rename a parameter, and fill the spare parameters the author reserved in the export settings (`assign`); it cannot add or remove one. A parameter is named by its control\'s path, such as `"Cutoff.value"`, and its values are the control\'s own, as `set` and `get` give them.\n\n'
    + '`origin()`, beside this module, says who made the change a handler is running for: a hand, a script, the DAW, the synth, or a project being opened. `automationIn` is raised when the DAW moved a parameter, and never for a change a script or a hand made.\n\n'
    + '```lua\n'
    + '-- Lua: a button starts a two-second sweep, written to the DAW as one move\n'
    + 'function onClick()\n'
    + '  state.step = 0\n'
    + '  ce.daw.beginGesture("Cutoff.value")\n'
    + '  startTimer("sweep", 20)\n'
    + 'end\n\n'
    + 'function onTimer(info)\n'
    + '  if info.id ~= "sweep" then return end\n'
    + '  state.step = state.step + 1\n'
    + '  set("Cutoff.value", state.step * 127 / 100)\n'
    + '  if state.step == 100 then\n'
    + '    ce.time.stopTimer("sweep")\n'
    + '    ce.daw.endGesture("Cutoff.value")\n'
    + '  end\n'
    + 'end\n'
    + '```',
  'ce.mpe': 'MPE gives each sounding note a MIDI channel of its own, so each note can bend, swell and change tone by itself: pitch bend for pitch, channel pressure for pressure, controller 74 for timbre. A zone is one manager channel and the member channels its notes use.\n\n'
    + 'A script plays notes by id: `noteOn` picks a free member channel, sends the note\'s starting bend, timbre and pressure there, and gives back the id; `express` moves one note; `noteOff` ends it and frees its channel. `zone` sets the zone up and tells the synth; without it, the first note sets up a lower zone of 15.\n\n'
    + 'MPE coming in is the other half: `listen` reads an MPE controller\'s notes back, so `noteIn` carries each note\'s id and `expressionIn` says how it moves.\n\n'
    + '```lua\n'
    + '-- Lua: an MPE controller\'s notes, played on the synth through MPE\n'
    + 'function onPanelLoad()\n'
    + '  state.out = {}\n'
    + '  ce.mpe.listen({ from = "controller" })\n'
    + 'end\n\n'
    + 'function onNoteIn(note)\n'
    + '  if note.from == "controller" then state.out[note.id] = ce.mpe.noteOn(note.note, note.velocity) end\n'
    + 'end\n\n'
    + 'function onExpressionIn(e)\n'
    + '  local out = state.out[e.id]\n'
    + '  if out then ce.mpe.express(out, { bend = e.bend, pressure = e.pressure, timbre = e.timbre }) end\n'
    + 'end\n\n'
    + 'function onNoteOffIn(note)\n'
    + '  local out = state.out[note.id]\n'
    + '  if out then ce.mpe.noteOff(out); state.out[note.id] = nil end\n'
    + 'end\n'
    + '```',
  'ce.ci': 'MIDI-CI lets a script ask a device who it is, read and change its properties, follow them as they change, and turn its profiles on and off. Most synths do not speak MIDI-CI, and say nothing: an empty answer to `discover` is the usual one.\n\n'
    + 'A device is found by `discover`, and named by its `muid`, a number it keeps until it is switched off. `get`, `set` and `subscribe` work on its named resources (property exchange): `DeviceInfo`, `ResourceList`, controller and program lists, and resources of its own whose names start with `X-`. `profiles` and `setProfile` work on its MIDI-CI profiles, agreed ways for a device to behave, which are not CONspire\'s device profiles.\n\n'
    + 'Nothing waits: every command that talks to a device returns at once and calls its function when the answer comes, or when it does not, after a timeout. The talking is done once, in the device layer, so the editor, the player and an exported plug-in, window open or shut, see the same devices and answers. It goes out on the role\'s own MIDI ports. Not yet tried against a real MIDI-CI device.\n\n'
    + '```lua\n'
    + '-- Lua: find the synth, and show the first four of its program names\n'
    + 'function onPanelReady()\n'
    + '  ce.ci.discover(function(found)\n'
    + '    for _, d in ipairs(found) do\n'
    + '      if d.matchesProfile then\n'
    + '        ce.ci.get(d.muid, "ProgramList", function(result)\n'
    + '          if not result.ok then return end\n'
    + '          for row = 1, 4 do ce.components.lcd.text("Programs", row, result.body[row] and result.body[row].title or "") end\n'
    + '        end)\n'
    + '      end\n'
    + '    end\n'
    + '  end)\n'
    + 'end\n'
    + '```',
  'ce.file': 'Librarian files: `.syx` banks, `.mid` files, JSON and text. A script never names a path. Every file comes from a dialog the person answered: `open` or `save` for one file, `folder` for a folder. The script gets a file value back, a table holding the file\'s `name`, `type`, `size`, `canWrite` and `isFolder` but never its folder, and passes it to `read`, `write`, `list` and `saveIn`.\n\n'
    + 'The rules no option turns off: only the types syx, mid, json, txt and csv; writing only where the person saved, or opened a file or chose a folder `writable`; a folder and nothing above or inside it; up to 8 MB a file; and every file value gone when the panel closes.\n\n'
    + 'The dialogs need the panel window: in the editor, and in an exported plug-in while its window is open. `syxSplit`, `syxJoin`, `midiRead` and `midiWrite` work on bytes the script already holds, and run everywhere.\n\n'
    + '```lua\n'
    + '-- Lua: import a bank and send it to the synth, message by message\n'
    + 'ce.file.open({ types = {"syx"}, title = "Import a bank" }, function(file, bytes)\n'
    + '  if not file then return end\n'
    + '  for _, message in ipairs(ce.file.syxSplit(bytes)) do ce.midi.sendSysex(message) end\n'
    + 'end)\n'
    + '```',
  'ce.verify': 'Asking the synth whether it holds what was sent. `coverage` says which parameters can be read back at all, and why not the rest, without sending anything. `check` compares the synth with the panel, `dump` asks for one dump twice to find values the synth changes by itself, and `write`, `probe` and `patch` send first and then read back: one value, one parameter at several values, or the whole sound.\n\n'
    + 'Every check returns at once and calls its function with a report when it is done; the same report is raised as onVerifyDone. A report names every parameter that matched, every one that differed, with both values, and every one that could not be checked, with the reason. The read-back is always a dump the synth sent after the check asked for it, never what the panel last sent.\n\n'
    + 'Only `write`, `probe` and `patch` change the synth, and `probe` puts the old value back. One check runs on a device at a time, and only the main synth can be asked.\n\n'
    + '```lua\n'
    + '-- Lua: a "Check" button that shows the result on an LCD\n'
    + 'function onClick()\n'
    + '  ce.verify.check(function(report)\n'
    + '    ce.components.lcd.text("Display", 1, ce.verify.summary(report, { width = 16 }))\n'
    + '  end)\n'
    + 'end\n'
    + '```',
  'ce.patch': 'A synth\'s sound as one value you can hold, change, compare, send and keep. `current` captures it, `morph`, `blend`, `random`, `mutate` and `merge` make new ones without sending anything, `diff` and `equal` compare two, and `apply` puts one on the panel and sends it the way the synth takes a patch.\n\n'
    + 'A patch is a table: `device` (the device profile\'s id), `role`, `scope` (which part of the synth: "voice" unless the profile names others), `name`, `values` (parameter id to value, in the parameter\'s own units; a choice is its id), `missing` (ids nothing is known for) and `source`.\n\n'
    + 'Every command that works on parameters takes the same choosing options: `groups`, `only`, `except`, `lock` and `include`. The transforms leave the patch name and the parameters the synth cannot be sent alone unless `include` names them. A profile can describe its patches in a `patch` section: which scopes a patch can hold and the dumps that read and send each, how `apply` sends one (`deliver`), and how `write` stores a slot.\n\n'
    + '```lua\n'
    + '-- Lua: a knob morphs from the patch kept as A to the one kept as B\n'
    + 'function onValueChange(value)\n'
    + '  ce.patch.apply(ce.patch.morph(ce.patch.load("A"), ce.patch.load("B"), value / 127), { live = true })\n'
    + 'end\n'
    + '```',
  'ce.keys': 'The computer keyboard on a panel: shortcuts, the keys held, a piano played from the letter keys, and which control has the keyboard. In the panel view only, the editor\'s preview and an exported plug-in with its window open; with the window shut there is no keyboard.\n\n'
    + 'Who gets a key, in order; a kept key goes no further: (1) typing into a text box or an LCD keeps every key; (2) the panic key; (3) shortcuts, those with a modifier at once and those without after the focused control; (4) the piano, when it is on; (5) the focused control\'s own keys, the arrows on a knob and Space on a button; (6) keyDown, for any script that listens, which keeps the key by returning true; (7) whatever is around the panel, the DAW or the editor. When the panel loses the keyboard (the window loses focus or is hidden, or the panel closes) every held key gets its keyUp and every piano note its note-off.\n\n'
    + '```lua\n'
    + '-- Lua: Ctrl+G picks a random voice; a help LCD shows every key the panel uses\n'
    + 'function onPanelReady()\n'
    + '  ce.keys.shortcut("Ctrl+G", function() run("Random.action") end, { description = "Random voice" })\n'
    + '  for row, s in ipairs(ce.keys.list()) do\n'
    + '    ce.components.lcd.text("Help", row, s.keys .. "  " .. (s.description or ""))\n'
    + '  end\n'
    + 'end\n'
    + '```',
  'ce.math': 'Helper functions for working out values: scaling a value from one range to another, curves, snapping, decibels, random numbers you can repeat, and colours. They only calculate — nothing changes on the panel until you pass the result to `set`.\n\n'
    + '**Colours that every colour command reads**\n'
    + '\n'
    + '| Written as | Example | Read as |\n'
    + '|---|---|---|\n'
    + '| Six hex digits | "#FF8800" or "FF8800" | #FF8800 |\n'
    + '| Eight hex digits, alpha first | "80FF8800" | #FF8800 (alpha ignored) |\n'
    + '| Three hex digits, with # | "#F80" | #FF8800 |\n'
    + '| A colour name | "red", "steelblue" | #FF0000, #4682B4 |\n'
    + '| rgb() or rgba() | "rgb(255, 136, 0)" | #FF8800 |\n'
    + '| hsl() or hsla() | "hsl(32, 100%, 50%)" | #FF8800 |\n'
    + '\n'
    + '**Not accepted.** The command writes an error to the console and returns no value.\n'
    + '\n'
    + '| Written as | Example |\n'
    + '|---|---|\n'
    + '| A number | 255 |\n'
    + '| Three hex digits without # | "F80" |\n'
    + '| # with four digits | "#F808" |\n'
    + '| Spaces around it | " #FF8800" |\n'
    + '\n'
    + 'Colour commands return "#RRGGBB" unless their description says otherwise.\n'
    + '\n'
    + '**Random numbers**\n'
    + '\n'
    + '- Every random command takes its numbers from the script\'s own random sequence.\n'
    + '- `ce.math.seed(n)` sets where that sequence starts. The same seed gives the same numbers every time: in every scripting language, in the editor and in the exported plugin.\n'
    + '- `ce.math.stream(name, fn)` gives a block of code its own separate sequence, so two parts of a script don\'t affect each other\'s numbers.',
  'ce.anim': 'Moving a value smoothly over time instead of jumping: to a target, with a spring, or through a shape you draw. Moves can wait, repeat, follow the tempo, and call you back when they finish. These keep working when the plugin window is closed, so they can also sweep a synth parameter.\n\n'
    + '- A required value that is missing or of the wrong type: the call is rejected with a console error.\n'
    + '- An option with a wrong value: a console warning, the first time only, and the fallback in its row is used.\n'
    + '- Number options also accept text that is a number, such as "500".',
  'ce.panel': 'Changing the panel itself from a script: creating, copying and removing controls, finding them, lining them up, and editing the lists inside a control such as its states and animations. Most of these need the panel window; each entry says so. While you preview, everything a script changes is put back when the preview stops — `ce.panel.keep` is how you keep it.',
  'ce.storage': 'Three ways to keep values for later. `state` holds them between one run of a handler and the next. Settings outlive the session: they can be stored with the panel, kept private to one script, or kept on this computer only. The JSON helpers turn a value into text and back.',
  'ce.draw': 'Drawing your own graphics on top of a control, from its script\'s onDraw. Set the colours and line style first, then draw shapes and text; everything is measured in pixels from the control\'s top-left corner.\n\n'
    + '- Drawing commands add to what is there: clear first.\n'
    + '- A coordinate or size that is not a number, or a size below 0: 0, with a console warning, the first time only.\n'
    + '- A shape wholly outside the control: a console warning, the first time only.\n'
    + '- An option with a wrong value: a console warning, the first time only, and the fallback in its row.\n'
    + '- A required value that is left out: rejected with a console error.\n'
    + '\n'
    + '**Colours that fill, stroke and gradient read**\n'
    + '\n'
    + '| Written as | Example |\n'
    + '|---|---|\n'
    + '| Six hex digits, the panel\'s form | "5B9BD5" |\n'
    + '| Eight hex digits, alpha first, the panel\'s form | "805B9BD5" (drawn with that alpha) |\n'
    + '| "#" with 3, 4, 6 or 8 digits, alpha last | "#F80", "#5B9BD580" |\n'
    + '| A CSS colour name, in any case | "red", "steelblue", "transparent" |\n'
    + '| rgb(), rgba(), hsl(), hsla() | "rgb(91, 155, 213)" |\n'
    + '| A gradient from `ce.draw.gradient()` | |\n'
    + '\n'
    + 'Not accepted: a number, three digits without "#", anything else: rejected with a console error; the colour in force stays.',
  'ce.image': 'The pictures a control shows — its background image and overlay, an image inside its text, and its icon — and the icon library they come from. These commands also tell you whether a picture will still be there after you export.',
  'ce.text': 'Fonts and lettering: which fonts are available, setting a control\'s type in one call, variable-font settings, and measuring text so it fits.',
  'ce.ui': 'Talking to the person using the panel: short messages, a line in the status bar, questions with buttons, a line of text to type, a pick from a list, and copying to the clipboard. For messages meant for you while you build the panel, use `log` instead.',
};

/** The five component families described by hand rather than by componentVerbs.js. */
const HAND_WRITTEN_COMPONENTS = {
  split: { label: 'Zone Splitter', summary: 'Splits the keyboard into zones, each with its own channel and transpose.' },
  phrase: { label: 'Phrase Sequencer', summary: 'A step grid whose rows are the notes of a scale.' },
  recorder: { label: 'Phrase Recorder', summary: 'Records what you play and loops it back.' },
  harmony: { label: 'Harmoniser', summary: 'Turns one played note into a whole chord.' },
  setlist: { label: 'Setlist', summary: 'Scenes you step through, for example from a footswitch.' },
};

/** A heading a reader can recognise for each module, after its ce.* name. */
const MODULE_TITLES = {
  'ce.core': 'values, events and the console',
  'ce.midi': 'sending and filtering MIDI',
  'ce.device': 'your synth',
  'ce.music': 'notes, scales and chords',
  'ce.time': 'timers and musical time',
  'ce.math': 'numbers, ranges and colours',
  'ce.format': 'a value as text',
  'ce.anim': 'smooth movement',
  'ce.panel': 'building and arranging the panel',
  'ce.storage': 'remembering things',
  'ce.patch': 'the synth\'s sound as a value',
  'ce.verify': 'checking what the synth holds',
  'ce.file': 'files, through the person\'s own dialogs',
  'ce.daw': 'The DAW',
  'ce.osc': 'OSC',
  'ce.mpe': 'MPE',
  'ce.ci': 'MIDI-CI',
  'ce.keys': 'the computer keyboard',
  'ce.draw': 'drawing',
  'ce.image': 'images and icons',
  'ce.text': 'fonts and lettering',
  'ce.ui': 'messages and questions',
};

/* ------------------------------------------------------------------ helpers */

// Turn an editor snippet into display code: fill tab-stop placeholders, mark the places where the
// reader's own code goes with `…`.
function displaySnippet(s) {
  if (!s) return '';
  let out = s
    .replace(/\$\{\d+:([^}]*)\}/g, '$1') // ${1:path} -> path
    .replace(/\$\{\d+\}/g, '…')          // ${1}      -> …
    .replace(/\$\{(\w+)\}/g, '$1');      // ${e}      -> e
  out = out.replace(/^(\s*)\$0(\s*)$/gm, '$1…'); // $0 alone on a line -> …
  out = out.replace(/\$0/g, '');                 // trailing $0 on a call line
  out = out.replace(/\$[1-9]/g, '…');            // a bare tab stop is where your code goes
  out = out.replace(/\breturn\s*$/gm, 'return …');
  return out.trimEnd();
}

function codeBlocks(member) {
  const lua = displaySnippet(namespacedSnippet(member, 'lua') === (member.signature ?? '') ? '' : namespacedSnippet(member, 'lua'));
  const js = displaySnippet(namespacedSnippet(member, 'javascript') === (member.signature ?? '') ? '' : namespacedSnippet(member, 'javascript'));
  if (!member.snippet) return '';
  if (!lua && !js) return '';
  if (lua === js) return `\n\`\`\`lua\n${lua}\n\`\`\`\n`;
  return `\n\`\`\`lua\n-- Lua\n${lua}\n\`\`\`\n\`\`\`js\n// JavaScript\n${js}\n\`\`\`\n`;
}

/** The in-page anchor of a heading — GitHub's rule, which the in-app viewer shares. */
const anchor = (text) => String(text).toLowerCase().replace(/[^\w\s-]/g, '').trim().replace(/ /g, '-');
const moduleHeading = (id) => `${id}: ${MODULE_TITLES[id]}`;
const moduleLink = (id) => `[${id}](#${anchor(moduleHeading(id))})`;

// A line break in a text is a rule of its own (a parameter's Range, Default, Invalid…): <br> in a
// cell and in a list item, which GitHub and the app's Help (utils/markdown.js) both render.
const cell = (text) => String(text ?? '').replace(/\|/g, '\\|').replace(/\n/g, '<br>');
const lines = (text) => String(text ?? '').replace(/\n/g, '<br>');

/** The value list a field accepts, as a sentence fragment. */
function valuesText(values) {
  const quoted = values.map((v) => `"${v}"`);
  return quoted.length > 1 ? `${quoted.slice(0, -1).join(', ')} or ${quoted.at(-1)}` : quoted.join('');
}

/** A table of the fields an object argument holds. */
function fieldTable(param, lifecycle) {
  const intro = lifecycle
    ? `**\`${param.name}\`** holds:`
    : `**\`${param.name}\`** can contain:`;
  const withDefault = !lifecycle && param.fields.some((f) => f.default || f.required);
  const head = withDefault
    ? ['| Name | Type | Default | What it does |', '|---|---|---|---|']
    : ['| Name | Type | What it is |', '|---|---|---|'];
  const rows = param.fields.map((f) => {
    const type = f.unit ? `${f.type} (${f.unit})` : f.type;
    // The list, unless the description already names every value in it. Every word from a list is
    // read in any case (utils/wordLists.js), and the line says so, as a description that names its
    // words does.
    const named = f.values?.every((v) => f.summary.includes(`"${v}"`));
    // (Not of what a handler is handed: that is read, not written.)
    const words = !lifecycle && f.values?.every((v) => typeof v === 'string') ? ' Case-insensitive.' : '';
    const values = f.values?.length && !named ? `\nOne of ${valuesText(f.values)}.${words}` : '';
    const what = `${f.summary}${values}`;
    if (!withDefault) return `| \`${f.name}\` | ${cell(type)} | ${cell(what)} |`;
    const def = f.required ? 'required' : (f.default ?? '—');
    return `| \`${f.name}\` | ${cell(type)} | ${cell(def)} | ${cell(what)} |`;
  });
  return `\n${intro}\n\n${[...head, ...rows].join('\n')}\n`;
}

function fieldTables(member) {
  const lifecycle = member.kind === 'lifecycle';
  return (member.params ?? []).filter((p) => p.fields?.length).map((p) => fieldTable(p, lifecycle)).join('');
}

const PANEL_WINDOW_ONLY = 'Panel window only.';
const PLUGIN_ONLY = 'Exported plugin only — never runs in the editor.';

/** The notes line under a heading: short name and where it works. */
function notesLine(member, { moduleRuntime = RUNTIME_ANY } = {}) {
  const notes = [];
  const path = member.kind === 'lifecycle' ? member.id : memberPath(member.id);
  if (path !== member.id) notes.push(`Short name: \`${member.id}\``);
  const rt = memberRuntime(member);
  if (rt === RUNTIME_WEBVIEW && moduleRuntime !== RUNTIME_WEBVIEW) notes.push(PANEL_WINDOW_ONLY);
  if (rt === RUNTIME_PLAYER) notes.push(PLUGIN_ONLY);
  return notes.length ? `\n*${notes.join(' · ').replace(/([^.])$/, '$1.')}*\n` : '';
}

/** The signature as the reader types it: the module path in place of the flat name. */
function headingSignature(member) {
  const sig = member.signature ?? member.id;
  if (member.kind === 'lifecycle') return sig;
  const path = memberPath(member.id);
  return sig.startsWith(member.id) ? path + sig.slice(member.id.length) : sig;
}

// A command's text beyond its description (docs/design/api-descriptions-handoff.md, "The fields"):
// its example, what each parameter is, the choice a function's answer makes, and "Good to know".
// Each parameter is named with its type and whether it is required, from the contract, so its own
// text does not have to say "Number required."; an options parameter's fields follow as a table.
const noteText = (note) => (typeof note === 'string' ? note : note?.text ?? '');
const described = (member) => (member.params ?? []).filter((p) => p.summary);
const paramHead = (member, p) => `\`${p.name}\` (${paramTypeLine(p, member)})`;
const fnName = (member) => (member.params ?? []).find((p) => p.type === 'function')?.name ?? 'fn';

/** Under a heading: the example, the parameters as a list, the answers as a table, the notes as a list. */
function memberDetails(member) {
  let out = '';
  if (member.example) out += `\nExample: ${member.example}\n`;
  const params = described(member);
  if (params.length) out += `\n${params.map((p) => `- ${paramHead(member, p)}: ${lines(p.summary)}`).join('\n')}\n`;
  if (member.returns?.length) {
    out += `\n| What \`${fnName(member)}\` returns | What happens |\n|---|---|\n`
      + `${member.returns.map((r) => `| ${cell(r.when)} | ${cell(r.then)} |`).join('\n')}\n`;
  }
  const notes = (member.notes ?? []).map(noteText).filter(Boolean);
  if (notes.length) out += `\nGood to know:\n\n${notes.map((n) => `- ${n}`).join('\n')}\n`;
  return out;
}

/** The same, run together for one cell of a table. */
function memberDetailsInline(member) {
  const parts = [];
  if (member.example) parts.push(`Example: ${member.example}`);
  for (const p of described(member)) parts.push(`${paramHead(member, p)}: ${cell(p.summary)}`);
  if (member.returns?.length) {
    parts.push(`What \`${fnName(member)}\` returns: ${member.returns.map((r) => `${r.when}, ${r.then.charAt(0).toLowerCase()}${r.then.slice(1).replace(/\.$/, '')}`).join('; ')}.`);
  }
  for (const n of (member.notes ?? []).map(noteText).filter(Boolean)) parts.push(n);
  return parts.length ? ` ${parts.join(' ')}` : '';
}

function memberEntry(member, level, opts) {
  return `${'#'.repeat(level)} \`${headingSignature(member)}\`\n\n${member.summary}\n${memberDetails(member)}${notesLine(member, opts)}${fieldTables(member)}${codeBlocks(member)}`;
}

function helperTable(helpers) {
  const rows = helpers.map((h) => {
    const short = memberPath(h.id) !== h.id ? ` Short name: \`${h.id}\`.` : '';
    return `| \`${cell(headingSignature(h))}\` | ${cell(h.summary)}${cell(memberDetailsInline(h))}${short} |`;
  });
  return ['| Function | What it does |', '|---|---|', ...rows].join('\n');
}

function eventTable(events) {
  const rows = events.map((e) => `| \`${e.fn}(${e.payload ?? ''})\` | ${cell(e.summary)} |`);
  return ['| Handler | When it runs, and what you get |', '|---|---|', ...rows].join('\n');
}

/* ------------------------------------------------------------------ the reference */

function languageTable() {
  const rows = SCRIPT_LANGUAGES.map((l) => {
    const n = LANGUAGE_NOTES[l.id];
    if (!n) throw new Error(`generate-scripting-manual: no LANGUAGE_NOTES entry for "${l.id}"`);
    return `| **${l.label}** | ${n.editor} | ${n.plugin} | ${n.note} |`;
  });
  return [
    '| Language | Runs in the editor | Runs in the exported plugin | Notes |',
    '|---|---|---|---|',
    ...rows,
  ].join('\n');
}

function moduleChapter(module, members) {
  const intro = MODULE_INTROS[module.id];
  const title = MODULE_TITLES[module.id];
  if (!intro || !title) throw new Error(`generate-scripting-manual: no intro or title for module "${module.id}"`);
  const windowOnly = module.runtime === RUNTIME_WEBVIEW
    ? `\n\nEverything in this chapter needs the panel window. With the window closed these commands do nothing and write a note to the log.`
    : '';
  const commands = members.filter((m) => m.kind !== 'helper');
  const helpers = members.filter((m) => m.kind === 'helper');
  const entries = commands.map((m) => memberEntry(m, 4, { moduleRuntime: module.runtime })).join('\n');
  const helperPart = helpers.length
    ? `\n#### Helper functions in ${module.id}\n\n${helperTable(helpers)}\n`
    : '';
  return `### ${moduleHeading(module.id)}\n\n${intro}${windowOnly}\n\n${entries}${helperPart}`;
}

function componentChapter(byModule, label) {
  const famById = Object.fromEntries(COMPONENT_FAMILIES.map((f) => [f.id, f]));
  // Every component's commands in full, as every other module's are (the owner's word on the LCD's
  // review, item 12): they were listed by name only, so the texts the picker, the hover card and
  // the explorer show were in the manual nowhere.
  const sections = COMPONENT_GROUPS.map((group) => {
    const items = group.modules.map((short) => {
      const id = `ce.components.${short}`;
      const fam = famById[short] ?? HAND_WRITTEN_COMPONENTS[short];
      if (!fam) throw new Error(`generate-scripting-manual: no description for component "${short}"`);
      const members = byModule.get(id);
      if (!members) throw new Error(`generate-scripting-manual: component module "${id}" has no members`);
      const entries = members.filter((m) => m.kind !== 'helper')
        .map((m) => memberEntry(m, 5, { moduleRuntime: RUNTIME_WEBVIEW })).join('\n');
      return `#### ${id}: ${fam.label}\n\n${fam.summary}\n\n${entries}`;
    });
    return `### ${group.label}\n\n${group.blurb}\n\n${items.join('\n')}`;
  });
  return `## Commands: ${label}

Many of CONspire's ready-made components — the Arpeggiator, the Envelope, the LCD and the rest —
can be driven from a script. Each component has a module of its own, named after it:
\`ce.components.arp.pattern("myArp", "up")\` sets the pattern of the arpeggiator called
\`myArp\`. They all follow the same pattern:

- The first argument is always the name of the component's control.
- A command that changes a setting tells you whether it took: true if it did, false — with a line
  in the script console saying why — if it did not, because the control is the wrong kind or the
  value is not one it accepts.
- Most commands that switch something on or off toggle it when you leave the value out:
  \`ce.components.arp.run("myArp")\` starts a stopped arpeggiator and stops a running one.
- \`read\` gives you the component's current settings.

Components live in the panel window, so these commands need the window open. Each component's
commands follow, grouped by what the component does, with what each one takes.

${sections.join('\n\n')}
`;
}

function reference() {
  const byModule = new Map(membersByModule().filter((g) => g.module).map((g) => [g.module.id, g.members]));
  const groups = MODULE_GROUPS.filter((g) => !g.componentGroups).map((group) => {
    const chapters = group.modules.map((id) => moduleChapter(moduleById(id), byModule.get(id) ?? []));
    return `## Commands: ${group.label}\n\n${group.blurb}\n\n${chapters.join('\n')}`;
  });
  const components = MODULE_GROUPS.some((g) => g.componentGroups)
    ? componentChapter(byModule, MODULE_GROUPS.find((g) => g.componentGroups).label)
    : '';
  return [...groups, components].join('\n');
}

/* ------------------------------------------------------------------ the page */

export function generateManual() {
  const FENCE_TAGS = { lua: 'lua', javascript: 'js', typescript: 'ts', python: 'python', cpp: 'cpp', csharp: 'csharp', java: 'java' };
  const crossLanguage = SCRIPT_LANGUAGES
    .filter((l) => SOURCES[l.id])
    .map((l) => `**${l.label}**\n\n\`\`\`${FENCE_TAGS[l.id] ?? ''}\n${SOURCES[l.id].trimEnd()}\n\`\`\``)
    .join('\n\n');
  const ctxLabels = SCRIPT_LANGUAGES.filter((l) => CTX_LANGUAGES.includes(l.id)).map((l) => l.label);

  const accessors = [
    '| Add to the path | What you get |',
    '|---|---|',
    ...VALUE_ACCESSORS.map((a) => `| \`${a.label}\` | ${cell(a.summary)} |`),
  ].join('\n');

  const hookRows = [
    ['onPanelLoad', 'The panel is opening; no controls exist yet.', 'Send the synth a start-up message.'],
    ['onPanelBuild', 'Before the controls appear.', 'Create or arrange controls from a script.'],
    ['onPanelReady', 'The controls exist. Runs again each time a plugin window reopens.', 'Ask the synth for its settings; fill the controls.'],
    ['onDraw', 'A control needs repainting.', 'Draw your own graphics on a control.'],
    ['onError', 'Any script on the panel failed.', 'Show the problem on the panel.'],
    ['onPanelClose', 'The panel window closes. Scripts keep running.', 'Stop things that only matter on screen.'],
    ['onPanelDestroy', 'The scripts are about to stop for good.', 'Send a final message to the synth.'],
    ['onDawSaveState', 'The DAW saves the project (exported plugin only).', 'Return what you want saved.'],
    ['onDawRestoreState', 'The DAW reopens the project (exported plugin only).', 'Read back what you saved.'],
  ];
  for (const [id] of hookRows) {
    if (!LIFECYCLE_HOOKS.some((h) => h.id === id)) throw new Error(`generate-scripting-manual: hook table names "${id}", which is not a hook`);
  }
  for (const h of LIFECYCLE_HOOKS) {
    if (!hookRows.some(([id]) => id === h.id)) throw new Error(`generate-scripting-manual: hook "${h.id}" is missing from the hook table`);
  }
  const hookTable = [
    '| Hook | When it runs | Typical use |',
    '|---|---|---|',
    ...hookRows.map(([id, when, use]) => `| \`${id}\` | ${when} | ${use} |`),
  ].join('\n');

  const hooks = LIFECYCLE_HOOKS.map((h) => memberEntry({ ...h, kind: 'lifecycle' }, 3)).join('\n');

  return `# CONspire Scripting Manual

This manual explains how to add behaviour to a CONspire panel with scripts, and describes every
command a script can use.

It has two parts. **Part 1** explains scripting from the ground up: what a script is, when it
runs, how it changes controls, and how it talks to your synth. Read it in order the first time.
**Part 2** is the reference: every hook, event and command, grouped by what it is for, so you can
look things up as you work.

Never written a CONspire script before? [Getting started](scripting-getting-started.md) walks you
through the screens step by step, and the [cookbook](scripting-cookbook.md) has ready-made
recipes for common jobs.

## Contents

**Part 1: Using scripts**

1. [What scripts are for](#1-what-scripts-are-for)
2. [Where scripts live](#2-where-scripts-live)
3. [When a script runs](#3-when-a-script-runs)
4. [Reading and changing the panel](#4-reading-and-changing-the-panel)
5. [Talking to your synth](#5-talking-to-your-synth)
6. [Hearing from your synth](#6-hearing-from-your-synth)
7. [Timers and musical time](#7-timers-and-musical-time)
8. [Remembering things](#8-remembering-things)
9. [When the plugin window is closed](#9-when-the-plugin-window-is-closed)
10. [Command names and modules](#10-command-names-and-modules)
11. [Choosing a language](#11-choosing-a-language)
12. [When something goes wrong](#12-when-something-goes-wrong)

**Part 2: Reference**

- [How to read the reference](#how-to-read-the-reference)
- [Numbers and units](#numbers-and-units)
- [Hooks](#hooks)
- [Events](#events)
${MODULE_GROUPS.map((g) => `- [Commands: ${g.label}](#${anchor(`Commands: ${g.label}`)})`).join('\n')}
- [Appendix A: The same script in every language](#appendix-a-the-same-script-in-every-language)
- [Appendix B: C++, C# and Java](#appendix-b-c-c-and-java)

---

# Part 1: Using scripts

## 1. What scripts are for

Most of a panel needs no code at all. You place a knob, bind it to a parameter of your synth, and
moving the knob changes the sound. A script is for everything the ordinary settings cannot do:

- making one control move another — a macro knob that turns three filters at once;
- reacting to the synth — showing the name of the patch it just switched to;
- asking the synth for all its settings when the panel opens, and filling every control;
- sending messages the device profile does not cover — notes, clock, a hand-built SysEx message;
- doing things on a timer — blinking a light, stepping through a pattern;
- changing how the panel looks while it runs, or asking the user a question.

Every script answers two questions: **when** should it run, and **what** should it do? The "when"
is a hook or an event, explained in [chapter 3](#3-when-a-script-runs). The "what" is your own
code plus the commands in Part 2.

Here is a complete script. It is attached to a knob and runs on \`onValueChanged\`: whenever the
knob is let go, it sets two other controls and sends a MIDI message:

\`\`\`lua
-- Lua
function onValueChanged(value)
  set("cutoff.value", scale(value, 0, 1, 80, 12000))
  set("resonance.value", scale(value, 0, 1, 0.1, 0.85))
  sendCC(1, 74, round(value * 127))
end
\`\`\`
\`\`\`js
// JavaScript
function onValueChanged(value) {
  set('cutoff.value', scale(value, 0, 1, 80, 12000));
  set('resonance.value', scale(value, 0, 1, 0.1, 0.85));
  sendCC(1, 74, round(value * 127));
}
\`\`\`

\`onValueChanged\` is the moment: the knob was let go. \`set\` changes another control, \`scale\` turns
the knob's value — which runs from 0 to 1 on this knob — into a frequency, and \`sendCC\` sends a
Control Change on MIDI channel 1.

## 2. Where scripts live

You write scripts in the **Behavior Designer**. Select a control and press **Script Editor** in the
Scripts / Logic area of the top bar. On the left, the panel's scripts are grouped by when they run
— Startup, Ready, Runtime, DAW state and Shutdown — and **+** adds a script to a group. On the
right is the code, with three settings above it:

- **Runs on** — the one event or hook this script answers, such as \`onValueChanged\` or
  \`onPanelReady\`. The script defines a function with exactly that name, and that is the function
  CONspire calls. [Chapter 3](#3-when-a-script-runs) explains what this means.
- **Attached control** — for a script in the Runtime group, which control it listens to. A new
  script starts as **Any control**, which means it runs for every control on the panel. Pick your
  control here unless that is what you want.
- **Language** — Lua, JavaScript, TypeScript, Python, C++, C# or Java. A script is stored exactly as
  you wrote it, in its own language.

Two things help while you type:

- **The picker** lists every control on the panel with its properties, and every command with its
  description. Click an entry and the call is written into your script, in your language.
- **The problems list** points out, as you type, a function that will never be called because it
  does not match **Runs on**, a command used where it cannot work, a component command aimed at the
  wrong kind of control, and a command from a module the panel has switched off. A misspelled
  control name is not caught there: it shows up in Test / Trace when the line runs.

Scripts are saved inside the panel file and go into the exported plugin with it.

### Trying a script out

Turn on the panel **preview** and use the panel; there is nothing to build. The first time, and
again after every change to the code, CONspire pauses the scripts and shows a notice asking whether you
trust them (on the canvas, a card in its bottom-left corner). Press **Enable scripts for this session** to run them. It asks because a script can send
MIDI to your instruments.

If something does not happen, open **Test / Trace**. It lists each handler as it runs, every
\`log(…)\` line, every error, and the MIDI sent with send commands such as \`sendCC\`. It does not
list every value a script sets, so add a \`log\` line when you want to see one.

Preview is a rehearsal. When you turn it off, everything it changed is put back — a knob you
turned, a colour a script set, a control a script created — so you can run a script a hundred
times without it slowly rewriting the panel you are building. To keep something a script did, say
so with \`ce.panel.keep()\`. Two things cannot be put back: MIDI that was already sent, and
settings saved with \`ce.storage.saveSetting\`.

## 3. When a script runs

A script does nothing until something calls it. Each script is called for **one** moment: the event
or hook in its **Runs on** setting. It defines a function with that name, and CONspire calls that
function every time the moment comes round. There are two kinds of moment.

### Hooks: moments in the panel's life

A hook is a fixed moment in the life of the panel. Roughly in the order they happen:

${hookTable}

The two that matter most are \`onPanelLoad\` and \`onPanelReady\`. During \`onPanelLoad\` the controls
do not exist yet, so do not read or set them there. By \`onPanelReady\` they do. In a plugin,
\`onPanelReady\` runs again each time the window is reopened, so put work that should happen only
once inside \`if info.firstTime\`. A script that runs on \`onPanelReady\`:

\`\`\`lua
-- Lua
function onPanelReady(info)
  if info.firstTime then
    ce.device.requestDump("patch")   -- ask the synth for its current sound
  end
end
\`\`\`
\`\`\`js
// JavaScript
function onPanelReady(info) {
  if (info.firstTime) {
    ce.device.requestDump("patch");  // ask the synth for its current sound
  }
}
\`\`\`

### Events: something happened

An event is something happening: a knob moved, a button was clicked, a note arrived from the synth,
a timer went off. Choose the event in **Runs on** and write the function of the same name. A script
that runs on \`onClick\`, attached to a button:

\`\`\`lua
-- Lua
function onClick(mouse)
  log("clicked at " .. mouse.x .. ", " .. mouse.y)
end
\`\`\`

Your function is given what it needs to know. When that is one thing, you get it directly:
\`onValueChanged(value)\`. When it is several things, you get one object that holds them:
\`onClick(mouse)\`, then \`mouse.x\` and \`mouse.y\`. The [events tables](#events) in Part 2 list
what each event gives you.

**Moving or let go?** Turning a knob raises two events. \`onValueChange\` runs again and again while
it moves; \`onValueChanged\` runs once when it settles. Use \`onValueChange\` for things on screen that
should follow the knob, and \`onValueChanged\` to tell the synth, so it is not flooded with every
step along the way.

### One script, one event

A script answers only the event in its **Runs on** box. If you write a second handler in the same
script — \`onPointerUp\` next to \`onPointerDown\`, or \`onTimer\` next to \`onPanelReady\` — it is
never called. To react to a second event, give it a script of its own, or listen for it with \`on\`.

### Listening with on

\`on(target, event, fn)\` asks CONspire to call \`fn\` whenever \`event\` happens on \`target\`. Name the
event by its handler name, such as \`"onValueChanged"\`; \`target\` is a control's name, or \`"*"\` for
anything. Put \`on\` calls at the top of a script, outside any function, so they are set up once,
when the script loads:

\`\`\`lua
-- Lua
on("cutoff", "onValueChanged", function(value)
  set("resonance.value", value * 0.5)
end)

on("*", "onNoteIn", function(note)
  log("note " .. note.note .. " on channel " .. note.channel)
end)
\`\`\`
\`\`\`js
// JavaScript
on("cutoff", "onValueChanged", (value) => {
  set("resonance.value", value * 0.5);
});

on("*", "onNoteIn", (note) => {
  log("note " + note.note + " on channel " + note.channel);
});
\`\`\`

Always write the full handler name, with \`on\` in front. The editor also understands the short form
(\`"valueChanged"\`), but the exported plugin does not once its window is closed. \`off(target, event)\`
stops listening again.

**Your own events.** Scripts can talk to each other. One announces an event with
\`emit("name", data)\`; every script listening with \`on("*", "name", fn)\` is called with the data.
When you need an answer back, give a function a name with \`defineAction\` in one script and call it
with \`run\` from another.

## 4. Reading and changing the panel

Everything on the panel has an address, called a **path**: the control's name, then the property,
joined by dots. \`get\` reads a path and \`set\` changes it:

\`\`\`lua
-- Lua
local hz = get("cutoff.value")
set("cutoff.value", 8000)
set("button2.background.fill.colour", "#5B9BD5")
\`\`\`

Upper and lower case do not matter in a path. When you rename a control, CONspire updates the
name in every script for you. A path that leads nowhere is not an error: \`get\` returns nothing,
and \`set\` writes a line to the script console and carries on. So check what \`get\` gave you before
doing arithmetic with it.

### Three ways to read a value

A control's value can be read and written in three forms. Add the one you want to the end of the
path:

${accessors}

\`.normalizedValue\` is what you want most often in scripts that link controls. A filter cutoff
from 20 to 20000 Hz and a resonance from 0 to 100 do not share units, but both run from 0 to 1 as
positions:

\`\`\`lua
set("resonance.normalizedValue", get("cutoff.normalizedValue"))
\`\`\`

The form's name can also go after the path as an argument of its own: \`get("cutoff",
"normalizedValue")\`, and \`set("cutoff", 0.5, "normalizedValue")\`. A name that is not one of the
three is refused with a message, and nothing is read or written. When it is a form written another
way, other capitals or the British "normalised", the message names the one to write.

### The script's own control: self

${SELF.summary}

\`self.get("value")\` reads the value of the script's own control, and \`self.set("value", 0.5)\`
sets it. Write it with a dot, not a colon, in Lua as well.

### The panel itself

Paths that start with \`panel\` reach the panel rather than a control: \`get("panel.width")\`,
\`set("panel.bgColour", "FF202020")\`. Its name, size and background can be read and changed this
way; the things that identify the panel, such as its file path, can only be read. Its colours
(\`bgColour\`, \`gridColour\`, \`gridSubColour\` and the image and texture tints) take what a
control's colour properties take, and refuse the same.

The colour of each of \`bgGradient\`'s stops is read the same way and stored as six digits,
RRGGBB, with no "#": \`set("panel.bgGradient.stops.0.color", "red")\` stores "FF0000". A stop has
no alpha of its own, because the gradient's opacity belongs to its layer (\`bgGradientOpacity\`),
so a colour with one, such as "80FF0000" or rgba() below 1, is refused. A control's gradients take
their stops the same way, \`Background.Fill.gradient\` and the rest, whether a stop is written by
its path or the gradient is written whole.

## 5. Talking to your synth

### Controls send their own MIDI

A control that is bound to a parameter of your synth sends MIDI when its value changes — and that
includes changes made by a script. \`set("cutoff.value", 8000)\` moves the knob *and* sends the new
cutoff to the synth. The **device profile** works out the message: it is the description of your
synth's parameters, messages and dumps that you make in Interrogator (device profiles). So a script
deals in parameter names and real values, and never needs to know the bytes.

### When nothing is sent

There is one exception, and it is deliberate. While a script is reacting to MIDI that came *from*
the synth, the values it sets are not sent back — otherwise the synth would receive its own
values as an echo, and a loop could start. You can change this either way for a block of code:

- \`noTransmit(fn)\` runs \`fn\` without sending the changes it makes with \`set\`. Use it when one
  click sets many controls, such as an Init Patch button, and you would rather send one dump at the
  end than fifty separate messages. Commands that send MIDI themselves, such as \`sendCC\`, still
  send inside the block.
- \`transmit(fn)\` runs \`fn\` and sends its changes even while reacting to the synth.

A script that runs on \`onClick\`, attached to an Init Patch button:

\`\`\`lua
-- Lua
function onClick(mouse)
  noTransmit(function()
    set("cutoff.value", 8000)
    set("resonance.value", 20)
    set("envAmount.value", 0)
  end)
  ce.device.sendDump("patch")   -- one message with everything
end
\`\`\`
\`\`\`js
// JavaScript
function onClick(mouse) {
  noTransmit(() => {
    set("cutoff.value", 8000);
    set("resonance.value", 20);
    set("envAmount.value", 0);
  });
  ce.device.sendDump("patch");  // one message with everything
}
\`\`\`

### Sending MIDI yourself

For anything the device profile does not cover, send the message directly: \`sendCC\`,
\`sendNRPN\`, \`sendNote\`, \`sendProgramChange\`, \`sendSysex\` and the rest of
${moduleLink('ce.midi')}. MIDI channels are always numbered 1 to 16, as on the
synth's display; CONspire does the conversion.

\`\`\`lua
sendCC(1, 74, 100)          -- CC 74, value 100, on channel 1
sendNote(1, "C4", 100, 500) -- play middle C for half a second
\`\`\`

### Presets, dumps and parameters

- \`ce.device.requestDump("patch")\` asks the synth for all its current settings in one message.
  When it arrives, the controls bound to those parameters are filled in for you.
- \`ce.device.sendDump("patch")\` sends the panel's current values to the synth in one message.
- \`ce.device.recallPreset(slot)\` switches the synth to a stored preset, using whatever message that
  synth needs.
- \`ce.device.write(id, value)\` changes a parameter by name without needing a control for it, and
  \`ce.device.read(id)\` gives you the last value the synth reported.

A panel can talk to more than one device. Each one is given a **role**, such as "mainSynth" (the
default). Commands that take a \`role\` argument use it to pick the device; \`ce.midi.route(role, fn)\`
sends everything inside \`fn\` to another device.

## 6. Hearing from your synth

When the synth sends something, CONspire raises an event. Start with the events at the top of this
list — they arrive already decoded by the device profile — and use the raw ones only for things the
profile does not describe:

- \`onParameterReceived(info)\` — the synth reported a parameter: \`info.parameter\`, \`info.value\`.
- \`onDumpReceived(dump)\` — a whole dump arrived; the bound controls are already filled in.
- \`onPresetChange(preset)\` — the synth switched preset, or the panel switched it.
- \`onNoteIn(note)\`, \`onNoteOffIn(note)\`, \`onCcIn(cc)\` — notes and controllers, decoded from MIDI.
- \`onMidiIn(midi)\`, \`onSysexIn(bytes)\` — any message, exactly as it arrived.

Choose one in a script's **Runs on** box, or listen with \`on("*", "onPresetChange", fn)\`. A
script that runs on \`onPresetChange\`:

\`\`\`lua
-- Lua
function onPresetChange(preset)
  ce.ui.status("Preset: " .. preset.name)
end
\`\`\`
\`\`\`js
// JavaScript
function onPresetChange(preset) {
  ce.ui.status("Preset: " + preset.name);
}
\`\`\`

Remember the rule from the previous chapter: anything you \`set\` while handling one of these
events is not sent back to the synth.

## 7. Timers and musical time

To run code later, or again and again, use a timer. This script runs on \`onPanelReady\`, where
it starts the timer. Because a script answers only one event, it listens for the timer with \`on\`:

\`\`\`lua
-- Lua
local lit = false

on("*", "onTimer", function(info)
  if info.id == "blink" then
    lit = not lit
    set("led.background.fill.colour", lit and "#FF4000" or "#301000")
  end
end)

function onPanelReady(info)
  ce.time.startTimer("blink", 500)        -- every half second
end
\`\`\`
\`\`\`js
// JavaScript
let lit = false;

on("*", "onTimer", (info) => {
  if (info.id === "blink") {
    lit = !lit;
    set("led.background.fill.colour", lit ? "#FF4000" : "#301000");
  }
});

function onPanelReady(info) {
  ce.time.startTimer("blink", 500);       // every half second
}
\`\`\`

- \`ce.time.startTimer(id, ms)\` repeats every \`ms\` milliseconds and calls \`onTimer\` with
  \`info.id\` set to the name you gave it. \`ce.time.stopTimer(id)\` stops it.
- \`ce.time.after(ms, fn)\` runs \`fn\` once, later.
- \`ce.time.syncTimer(id, beats)\` and \`ce.time.afterBeats(beats, fn)\` do the same in beats, and
  follow the tempo.
- \`onBeat\`, \`onBar\` and \`onTransport\` tell you when a beat or bar passes and when playback
  starts or stops.

Musical timing is accurate to about a thirtieth of a second. That is plenty for lights, displays
and stepping a pattern, but not for timing audio: leave that to the synth.

## 8. Remembering things

Variables in your script last only as long as the script does. CONspire gives you three places to
keep things for longer:

- **\`ce.storage.state\`** keeps values between one run of a handler and the next — a counter, the
  last note played. It is private to the script and starts empty whenever the script is reloaded.
- **Settings** — \`ce.storage.saveSetting(key, value)\` and \`ce.storage.loadSetting(key, fallback)\` —
  last beyond the session. A setting can be stored with the panel (the default), kept private to one
  script, or kept on this computer only.
- **The DAW project.** In an exported plugin, \`onDawSaveState\` lets you add your own values to the
  project when the DAW saves it, and \`onDawRestoreState\` gives them back when the project is
  reopened.

## 9. When the plugin window is closed

Your scripts can run in two places:

1. **With the panel window open.** That is the editor's preview, and the plugin's window when
   someone has it open in their DAW.
2. **With the window closed.** In a DAW, people close plugin windows all the time. The plugin
   keeps working, and so do your scripts: timers keep ticking and MIDI keeps arriving. There is
   just nothing on screen.

Most commands work the same in both places. A few need the window, because they deal with what
is on screen: drawing, images and fonts, messages and questions, the ready-made components, and
building the panel. With the window closed they do nothing and write a note to the log instead.
In the reference these are marked **${PANEL_WINDOW_ONLY.replace(/\.$/, '')}**, or the whole
chapter says so. Two hooks work the other way round: \`onDawSaveState\` and \`onDawRestoreState\`
only run in the exported plugin, because only a DAW saves projects.

So if a script must keep working with the window closed — a timer that keeps sending MIDI, for
example — use only commands without that mark. A script can also check while it runs:
\`ce.has("ce.draw")\` is true only when drawing is available right now.

## 10. Command names and modules

Commands are grouped into **modules** by what they are for: \`ce.midi\` for MIDI, \`ce.device\` for
the synth, \`ce.time\` for timers, and so on. A command's full name says which module it is in:
\`ce.midi.sendCC\`, \`ce.time.startTimer\`. The picker writes these full names for you, and Part 2
is organised by them.

The basic commands — \`set\`, \`get\`, \`on\`, \`log\` and the others in
${moduleLink('ce.core')} — are used so often that they have no prefix.

Most commands also have a **short name** that works on its own: \`sendCC\` for \`ce.midi.sendCC\`,
\`startTimer\` for \`ce.time.startTimer\`. Both names do exactly the same thing, so use whichever
you prefer. Where the short name is different from the end of the full name, the reference says
what it is — \`deviceRead\` for \`ce.device.read\`, for example.

You do not normally need to think about modules: CONspire switches on the ones your scripts use.
If you choose them by hand instead, in the **Scripting Modules** list on the Export tab, a command
from a module you left out does nothing and prints a message naming the module to add. Leaving the
list empty lets CONspire choose again.

## 11. Choosing a language

The commands are the same in every language. Choose the one you are most comfortable with; if
you have no preference, Lua and JavaScript are the simplest and run everywhere.

${languageTable()}

A script works on its panel, not on the computer, whatever its language. It reads and writes
files through \`ce.file\` and reaches other programs through MIDI and \`ce.osc\`. It cannot start a
program, open a file by itself, use the network directly or load native code, so a panel from
somebody else cannot do more on your computer than a panel can. In Lua there is no \`io\`, \`os\`,
\`loadfile\` or \`dofile\`. In Python, \`open\`, \`subprocess\`, \`socket\` and \`ctypes\` raise a
\`PermissionError\`; the rest of its library works.

In Lua, JavaScript, TypeScript and Python every command is a plain function: \`set(…)\`,
\`sendCC(…)\`. In ${ctxLabels.join(', ').replace(/, ([^,]*)$/, ' and $1')}, a handler is given an object called \`ctx\` and
the commands are reached through it: \`ctx.set(…)\`, \`ctx.sendCC(…)\` — in C#, \`ctx.SetValue(…)\`
and \`ctx.SendCC(…)\`. [Appendix A](#appendix-a-the-same-script-in-every-language) shows one script
in every language. The examples in this manual are in Lua and JavaScript.

## 12. When something goes wrong

One rule holds everywhere: **a broken script never takes the panel down with it.** In practice:

- **A script fails.** That one handler stops; every other script and the panel carry on. The error
  is shown in the editor's script console with the script's name, and in an exported plugin it is
  written to the log file. It is never silent, and it never pops up a dialog. If you want the panel
  to show it, write an \`onError\` hook.
- **\`set\` names a control that does not exist.** A line appears in the script console
  (\`set: control "…" not found on the active panel\`) and the script continues.
- **\`get\` names a control or property that does not exist.** It returns nothing — \`nil\` in Lua,
  \`undefined\` in JavaScript, \`None\` in Python — so check before doing arithmetic with it.
- **A component command is aimed at the wrong kind of control** (an arpeggiator command at a knob,
  say). A line in the console says what was expected, and nothing changes.
- **A command is given a value it does not know** — an unknown scene name, a step outside the grid.
  Nothing happens, and a line in the console says why, so a button never just seems dead.
- **A script runs away** — an endless loop, a function that calls itself forever, a flood of MIDI.
  Safety limits stop it without disturbing the panel, and say so in the console.

Scripts can only reach the panel and the commands in this manual: no files, no network, nothing
else on your computer.

---

# Part 2: Reference

## How to read the reference

Each command is shown the way you type it, with its arguments:

- **\`[ ]\`** marks an argument you can leave out: \`ce.time.after(ms, fn)\` needs both, while
  \`ce.ui.dismiss([id])\` works with or without one.
- **\`->\`** says what the command gives back: \`ce.midi.checksum(…) -> number\`. "Returns nothing"
  means \`nil\` in Lua, \`undefined\` in JavaScript and \`None\` in Python.
- **\`opts\`** is a table (Lua) or object (JavaScript) of optional settings, such as
  \`{ duration = 500 }\` or \`{ duration: 500 }\`. When a command takes one, a table lists what it can
  contain and what each setting is when you leave it out. A setting that is not in that table
  refuses the whole command: nothing is done, the script console names the setting and lists the
  ones the command has, and the command gives back what it gives whenever it refuses: false from a
  command that says whether it worked, 0 from one that counts what it changed, an empty list from
  one that gives a list, a result whose \`ok\` is false from \`ce.device.recallPreset\`, and
  otherwise nothing. So a misspelling such as \`{ duraton = 500 }\` cannot pass for a setting that
  worked, with the panel window open or closed.
- ***Short name*** gives the other name a command answers to (see
  [chapter 10](#10-command-names-and-modules)).
- ***${PANEL_WINDOW_ONLY.replace(/\.$/, '')}*** means the command needs the panel window
  ([chapter 9](#9-when-the-plugin-window-is-closed)).

Examples are in Lua and JavaScript; when the two are written the same way, there is one example.
A \`…\` in an example is where your own code goes.

## Numbers and units

The same conventions hold everywhere:

| What | Range or form |
|---|---|
| MIDI channel | **1 to 16**, as on the synth (CONspire converts it for the wire) |
| CC number, 7-bit value | 0 to 127 |
| NRPN value | 0 to 16383 (14-bit) |
| Note number | 0 to 127; middle C is **C4 = 60** |
| \`.normalizedValue\` | 0 to 1 |
| Colours | \`"#RRGGBB"\` text, such as \`"#5B9BD5"\` |
| Times | milliseconds |
| Keys and scale degrees | key: 0 = C … 11 = B; degrees count from 1 |
| Scenes and sequencer steps | count from 1, or by name where the command says so |
| Preset slots | count from 0, across all banks, as the device profile numbers them |

## Hooks

Hooks are the fixed moments in the life of a panel; [chapter 3](#3-when-a-script-runs) explains
them. Choose one in a script's **Runs on** box and define the function of the same name.

${hooks}
## Events

Choose an event in a script's **Runs on** box and define the handler function of the same name, or
listen for it from any script with \`on(target, "onValueChanged", fn)\`, giving the handler name.
[Chapter 3](#3-when-a-script-runs) explains both.

### Control events

Raised by the control the script belongs to.

${eventTable(CONTROL_EVENTS)}

### Panel events

${eventTable(PANEL_EVENTS)}

### Time events

Raised while the transport plays. Accurate to about a thirtieth of a second — right for lights and
displays, not for timing audio.

${eventTable(TIME_EVENTS)}

### Synth and MIDI events

Raised when something arrives from a device. Values you \`set\` while handling these are not sent
back to the synth ([chapter 5](#5-talking-to-your-synth)).

${eventTable(DEVICE_EVENTS)}

### Component events

Raised by the ready-made components. Listen with \`on("*", "onStep", fn)\` to hear from every
component, or put the component's name in place of \`"*"\`. These need the panel window.

${eventTable(COMPONENT_EVENTS)}

${reference()}
---

# Appendix A: The same script in every language

The script from [chapter 1](#1-what-scripts-are-for), written in every language CONspire supports.
These are not hand-copied: each one is checked by that language's own tools whenever CONspire is
built, so they always work as shown.

${crossLanguage}

# Appendix B: C++, C# and Java

In the editor, C++, C# and Java scripts are run directly from their source, so a handler moves real
controls as you type, without a compiler. This covers a large part of each language: functions and
lambdas, structs with methods, enums, \`if\`, \`for\`, \`while\` and \`switch\`, range-for, the
common containers (\`vector\`, \`array\`, \`map\`, \`string\`) and their everyday methods, the
\`<algorithm>\` and \`<numeric>\` functions, \`try\`/\`catch\`, casts, and \`printf\` and
\`std::cout\`, which print to the script console.

It does not cover templates you write yourself, classes (use structs instead), pointer arithmetic,
\`goto\`, or other libraries. Using one of those gives a clear error rather than a wrong result.
Note that every number is a decimal number in the editor, so dividing two whole numbers is not
rounded down.

**In the exported plugin these scripts are compiled**, and only the core commands are available
there: \`set\` and \`get\` (also spelled \`setValue\` and \`getValue\`), \`log\`, \`sendCC\`,
\`sendNRPN\`, \`sendSysex\` (a list of bytes or hex text), and \`clamp\`, \`scale\`, \`round\`,
\`snap\`, \`lerp\` and \`curve\`, which give exactly the same answers as in the editor. In C# each of
these also has its capitalised .NET name (\`SetValue\`, \`Log\`, \`SendCC\`, \`Scale\` …), the event's
fields are \`e.Value\` and \`e.FirstTime\`, and the handler may be called \`OnValueChanged\`.
Everything else that \`ctx\` offers works in the editor but not in the exported plugin — so keep a
script you mean to export to this core, or write it in Lua or JavaScript.

Two more things to know:

- In Java, \`ctx.get\` returns an \`Object\`, because a value can be a number, text or true/false.
  Read it as the type you want with \`ctx.getDouble\`, \`ctx.getInt\`, \`ctx.getString\` or
  \`ctx.getBoolean\`, which work the same in the editor and the plugin and never fail:
  \`getDouble\` gives a number as it is, true/false as 1 or 0 and anything else as 0; \`getInt\` is
  the same with the fraction dropped; \`getString\` gives text, or \`""\` for anything else;
  \`getBoolean\` gives true/false, or whether a number is not zero. Do not write
  \`(int) ctx.get(…)\` or \`(Integer) ctx.get(…)\`: it compiles, then fails, because a number comes
  back as a \`Double\`. The editor points out such a read, with the typed read to use instead.
- Only the handler for the script's own event is compiled, and \`setup\` is not called, so listeners
  added there with \`on(…)\` work in the editor only.

---

*This manual is generated from the same list of commands the editor uses, so it always matches
your version of CONspire. To change it, edit \`CE/web/src/CE_Application/scripting/panelApi.js\` or
\`CE/web/scripts/generate-scripting-manual.mjs\` and run \`npm run docs:manual\` in \`CE/web\`.*
`;
}

/* --------------------------------------------------------------------- main */

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  writeFileSync(OUT, generateManual());
  console.log(`wrote ${OUT}`);
}
