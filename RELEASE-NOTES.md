# CONspire 0.2.0 — beta

Editors for hardware synthesisers, that are instruments in their own right. Bind a panel to a
device, then give it chord pads, an arpeggiator, four kinds of modulation and a transport that
follows your DAW — and export the result as a plugin.

## Coming from CEditor

This beta is CEditor under its new name, CONspire. It does not open files saved by CEditor.

**Remove CEditor first.** Uninstall it (Windows Settings → Apps), then install CONspire. CONspire
keeps its settings and files in new folders, under Modus Operandi, so nothing of the old program
carries over by itself, and the two would only confuse each other.

**Bring your own work across as a copy.** With a source checkout,
`node tools/scripts/mo-convert-copies.mjs "<your folder>" "<a new folder>"` copies your panels, device
profiles, components, control sets and animations into the new folder, with the new names and file
types (`.conspire`, `.mo-device.json`). It never changes the originals, and it lists every file it
changed and anything it did not recognise. Open the copies in CONspire.

**HoSTage is a program of its own now.** It used to be a tab in CEditor; it has its own installer.

## Three things to know before you install

**Windows release candidate.** The local Windows Release build is the verification target.
The macOS and Linux build paths remain unverified; neither has a release artifact.

**Unsigned.** No Authenticode certificate yet, so Windows SmartScreen will warn you about the
installer, and about every plugin you export. It is not a sign anything is wrong — it is a sign
nothing has been signed. Choose *More info → Run anyway*. A certificate is planned before 1.0;
the app tells you the same thing in **About** and on the **Export** tab.

**VST3, CLAP and LV2 export without a compiler.** The installer includes player templates, Node
and the export scripts. It exports VST3, CLAP and LV2 panels using Lua, JavaScript and TypeScript
without Visual Studio or a source checkout, into Documents → CONspire → Exports. A CLAP is exported
as a folder holding the `.clap` and its panel, and an LV2 as its bundle with the panel inside;
install the whole folder either way. Extra native script runtimes require the compiling exporter.
Unsupported runtimes are refused with an explanation.
The build log now says what the panel's bytes are made of: the document against its compact form,
controls by type, the heaviest section inside parts, embedded media with repeats, and carried
fonts. The panel inside a plug-in is written compact; the plug-in parses it, nobody reads it.
New panels select VST3 only; saved format choices are retained.

Animations: a fill, text or border colour transitions between states (the two colour choices
that silently did nothing now work), and an animation's easing can be a **spring**: it overshoots
and settles, with damping and bounce, the same curve a script gets from `ce.anim.spring`. Two new
kinds sit beside the transition. **Keyframes** play a shape of their own on one part — a pulse, a
blink — while a state holds, on the beat, or from a script. A **sequence** runs along a time axis,
one track per change, with a timeline in the Animation tab to drag and edit keyframes on, a
playhead that poses the control on the canvas, and Play. A sequence can loop, hold its last frame while the state that started it stays,
or follow the control's value like a scrubbed film. A track can be a part's transform, opacity or
colour, one of the control's value channels, or a filmstrip part's frame, so a filmstrip knob
turns on the sequence too.

**Scripts written for an earlier build: zones and phrase cells now count from 1.** The Zone
Splitter's verbs (`ce.components.split.mute`, `channel`, `transpose` and `point`) and
`ce.components.phrase.cell` count from 1, as the panel labels them and as every other component verb
counts, so zone 1 is the one labelled "Zone 1". They counted from 0, so a script that names a zone, a
step or a row by number now reaches the one before the one it meant: add 1 to each. Zone 0 and step
0 are refused, and the console says the range. A zone named by its label works as it did.

**Scripts written for an earlier build: some `ce.math` answers have changed.**

- `randomFloat(5)` gives a number from 0 up to 5. It was between 1 and 5.
- `random` gives only whole numbers inside its range: `random(1.5, 3.5)` gives 2 or 3, where it
  could give 1. A range with no whole number in it, such as 1.2 to 1.8, is refused.
- `hslToHex` with a negative hue gave the wrong colour in the editor and in JavaScript scripts; -120
  is blue now, as it was in Lua and Python. A saturation or lightness below 0 is held at 0.
- `angleOf` of the same point twice is 0. It was 180 in the editor and in JavaScript scripts.
- A number written as text, such as "128", is read as one in every language (Python read it as 0).
  A value that is not a number is refused in `rgbToHex`, `hslToHex`, `mixColour`, `snap` and `lerp`,
  where it was read as 0 or gave NaN, and the console says which one.

**Scripts written for an earlier build: `ce.anim` rejects a control the panel does not have.**

- `ce.anim.to`, `ce.anim.spring` and `ce.anim.envelope` given a control name the panel does not
  have, such as a misspelt `"cutof"`, return false and write one error to the console. The move
  used to start: it returned true, wrote an error on every step, and called `done` with true at
  the end. A list with such a name in it is rejected whole, as a list with a colour property is.
- An empty path, or none, writes an error to the console. It returned false without a word.
- A `damping` below 0 is replaced by the default, 6, with a console warning. It made the spring
  grow without limit instead of settling.
- A `curve` that cannot be used (an unknown name, control points out of range, or a value that is
  neither a name nor four numbers) is warned about once per command, as every other option is, and
  the move is linear. It was logged on every call, and the last case was linear in silence.
- A `from` that is not a number ("abc", true) starts from the current value, with a console
  warning. It started from 0 or 1 in silence.
- A `stagger` below 0 is replaced by 0, with a warning. It gave each path a delay below 0, and the
  warning named `delay`.
- A `repeat` that is not a number runs the move once, with a warning. It was silent.
- A `done` that is not a function is reported with a warning. It was dropped in silence.
- `ce.anim.envelope` with a `from` or `to` that is not a number uses the default (0 and 1), with a
  warning. "abc" was read as 0 and true as 1 in silence, so `to = "abc"` held the whole move at 0;
  in Python, "abc" raised an error.
- `ce.anim.envelope` with fewer than two points writes an error to the console, as every other
  rejection does. It wrote a plain line.

**Scripts written for an earlier build: `ce.draw` says more.**

- `ce.draw.clear` with a control name the panel does not have, or from a script attached to no
  control and given no name, writes an error to the console. It returned false in silence.
- `ce.draw.stroke` with a `dash` that is not a list, or a `cap` or `join` that is not one of its
  words, draws the default as before, but reports it as a warning, not an error: an error now
  always means the call did nothing.
- `ce.draw.stroke` with a `width` that is not a number above 0, or a `dashOffset` that is not a
  number, draws the default (1, and no offset) with a warning. Both were silent.
- A shape command with a required coordinate, size or text left out (`drawRect(0, 0)`,
  `drawText(0, 10)`) writes an error to the console and draws nothing. It drew at 0, or wrote no
  text, in silence. A size or radius below 0 is 0, with a warning; it drew nothing in silence.
- `ce.draw.gradient` with `stops` left out, not a list, or fewer than two colours writes an error
  and returns nothing. It returned nothing in silence, and read text in place of the list as its
  letters, so `"red"` was three stops, the first of which "is not a colour". An `angle` that is
  not a number is 180, with a warning.
- `ce.draw.path` with fewer than two points, or `points` that is not a list, writes an error and
  draws nothing; it drew nothing in silence. A pair that is not two numbers, and a trailing value
  with no partner, are left out with a warning. `ce.draw.lines` leaves out an item that is not a
  segment with a warning. Each was silent.
- `ce.draw.grid`: `columns` or `rows` given with a spacing wins over it, with a warning; a
  fraction of a column or row is rounded, with a warning; a count or spacing that cannot be used
  is ignored, with a warning; `x`, `y`, `width` and `height` are read as every shape's numbers are.
  Each was silent, and a fraction of a column drew a grid with no closing line.
- `ce.draw.polygon` with `sides` below 3, a fraction or not a number draws three sides, or the
  rounded number, with a warning, and a `rotation` that is not a number is 0 with a warning. Both
  were silent.
- `ce.draw.transform` with an option that is not a number uses its default, with a warning; `cx`
  without `cy`, or the reverse, rotates about the top-left corner with a warning. Both were silent.
- `ce.draw.text` and `ce.draw.measure` with a `size` that is not a number above 0 use 12, with a
  warning; `ce.draw.measure` with `text` left out writes an error and returns nothing (it measured
  ""), and a pixel `scale` it cannot use is 1 with a warning. `ce.draw.image` with a `fit` that is
  not "fill", "contain" or "cover" draws "fill", with a warning. Each was silent.
- `ce.draw.clip` with some of its four numbers left out writes an error and leaves the clip as it
  was; it took the missing ones as 0, which hid everything drawn after it. `ce.draw.blend` with no
  mode writes an error and leaves the blend as it was; it was "normal". `ce.draw.batch` with
  something that is not a function writes an error; it returned false in silence.
  `ce.draw.redraw` with a control name the panel does not have names it; it said "no control to
  redraw", which reads as the script's attachment being wrong when its spelling is.

**Scripts written for an earlier build: `ce.time` says more, in every language.**

- A musical helper with a number it cannot do without left out (`ce.time.position()`,
  `ce.time.beatsToMs()`, `ce.time.swing(1)`) writes an error to the console and returns nothing.
  It used the default without a word: bar 1, 0 ms, no swing. `beatsPerBar`, `max` and `bpm` keep
  their defaults, and say nothing.
- `ce.time.startTimer` and `ce.time.syncTimer` with no id, or "", write an error and start nothing;
  `syncTimer` started a timer called "". `ce.time.stopTimer` with no id writes an error; an id that
  is not running is still not a mistake.
- `ce.time.after` and `ce.time.afterBeats` with something that is not a function write an error
  that names the call; it was a plain line in `after`'s words for both. With no tempo to work from,
  `syncTimer` and `afterBeats` write an error, where it was a plain line: the call did nothing.
- `ce.time.tap` and `ce.time.clockTempo` with a list that is not one write an error; they returned
  nothing as if the taps were too few. An item that is not a number above 0 is left out with a
  warning, and a `resetMs` that is not a number above 0 is 2000 with a warning; both were silent,
  and a `resetMs` of 0 or below made every gap "after a pause".

**Scripts written for an earlier build: a component verb's text left out is refused.**

- A component verb that sets text (`ce.components.lcd.valuePrefix`, `ce.components.lcd.editText`,
  a `label`, a glyph's `bits`) called with the text left out writes an error to the console and
  changes nothing. It wrote "" in silence. An empty text given on purpose is still written.
- Every component verb has an example, a note saying what it returns, and a text for each
  parameter with its range and what is rejected, in the Insert picker, the hover card and the API
  explorer. The LCD Display's verbs say what each setting is: the scrolling speed in characters
  per second, the blink period in milliseconds, the value the {value}, {pct} and {bar} tokens show,
  that brightness 0 is the dimmest and still lit, that a control linked as the source sets the
  brightness or the value whatever a script writes, and that a script's edit-field text is not held
  to the characters and length that typing is.
- `ce.components.lcd.cursorAt` keeps the cursor on the display: a column or row past the
  display's own size is its last column or row, with a console warning the first time. It took
  anything up to 256, and column 40 of a 16-column display put the cursor nowhere. A fraction is
  rounded, so `read` gives back the cell the cursor is drawn on.
- A verb that takes two numbers (`cursorAt`, `joystick.move`, `timbre.move`, `kinetic.launch`,
  `kinetic.velocity`, `constellation.probe`) given one that is not a number is refused with a
  console error and moves nothing. It moved the other one and dropped this one without a word.
  Either number may still be left out to move only the other.
- The LCD Display's inspector counts the cursor's row and column from 1, as scripts do. It counted
  from 0, so its column 0 was a script's column 1.
- `ce.components.lcd.blinkRate` takes 60 to 5000 ms, as the display and the inspector do: 50 to 59
  are 60, with a console warning the first time. They were stored as given and drawn as 60. The
  inspector's Blink Rate stops at 5000, as a script does.
- A component verb that switches something on or off reads the text "false", "off" and "0", in
  any case, as off, as it reads `false`, 0 and "". Any text but "" was on, so
  `ce.components.lcd.blink("Screen", "false")` or `"OFF"` switched blinking on. This is every
  on/off verb of every component, 134 of them, the Arpeggiator's `mute` among them.
- A component verb that takes a word from a list reads it in any case: `ce.components.lcd.scroll
  ("Screen", "LEFT")` is "left", and `read`, `size`, `fill`, `insert` and `remove` take a verb's
  name in any case too. A word in another case was refused. Control names and a pixel display's
  element names were matched in any case already.
- Every word a script takes from a list the app defines is read in any case, and with spaces
  around it, in the panel window and with it shut: blend modes, stroke caps and joins, image fits
  and alignments, text styles, the arrangement words, easing curves, `ce.math`'s curve, shape and
  crossfade names, note names (`"c4"`, `"eb4"`), byte order, a checksum's name, scale, chord, arp
  pattern and voice-leading names, the storage scope, a message's kind, and `get`'s and `set`'s
  value form. A capital letter was refused (`"Dorian"`, `"NormalizedValue"`, `"Multiply"`), drew or
  played the default (`"COVER"`, `"EXP"`, `"DOWN"`), or, for `to7bit`'s `"MSB"`, reversed the bytes.
  A name you or a script make up is matched as it was; a control's and an element's, in any case,
  as they always were.
- `ce.components.lcd.animPreset` and `ce.components.pixel.animPreset` take one of the six presets,
  "wave", "scanner", "rain", "starfield", "spinner" or "plasma". Any other word is refused with a
  console error that lists them; it was stored, and the display drew no animation.
- `ce.components.lcd.glyph` reads each row between "|" on its own, padding a short one with
  unlit cells: `"#|#|#"` is a dot in each of three rows. The rows ran into each other, and it lit
  three dots of the top row. A character that is not a cell (`"abc"`), more than eight rows or a
  row longer than five is refused with a console error saying which; it was stored, and the slot
  drew nothing or cut the glyph off.
- `ce.components.lcd.text` called with the text left out, or nil, None or null, writes an error to
  the console and changes nothing, as the other text verbs do. It blanked the line. `""` still
  blanks it.
- Every component parameter counted from 1 (a row, a slot, a pad, a step, a position for `read`,
  `insert` or `remove`) says that a fraction is rounded, as it always was: row 1.5 is row 2.
- An LCD Display's layouts have text of their own, shown wherever no zone paints, with `{value}`,
  `{pct}` and `{bar}` filled in. `ce.components.lcd.text` writes it on the layout showing; on a
  display with layouts it wrote lines that were never drawn. The inspector's Text rows edit the
  layout being edited, "+ Enable" gives the first layout the lines so the screen does not go
  blank, and every list of layouts shows each one's number beside its name ("1 · Home").
- `ce.components.lcd.text`, `clear` and `read` take a position: a row, as before, or a table
  naming the layout, the row and the column. `text("Screen", {row = 2, col = 15}, "X")` writes from
  column 15 and keeps the rest of the row; `clear("Screen", {layout = 2, row = 4, col = {5, 10}})`
  blanks columns 5 to 10 of row 4 of layout 2; `read("Screen", "text", {row = 1, col = 3})` gives
  one character. A layout is its number or its name; a range is a list, `col = {5, 10}`. A part the
  display does not have is refused with a console error that says why.
- `ce.components.lcd.clear("Screen", 2)` blanks row 2. It blanked every row, the 2 dropped.
- `ce.components.lcd.animSpeed` and `ce.components.pixel.animSpeed` take 0.1 to 5, as the inspector's
  preset Speed does; past it, the nearest end with a console warning the first time. They took 0 to
  16, and 0 played at normal speed.
- The scripting manual describes every component command in full: what it does, an example, each
  parameter and what comes back. It listed them by name only.
- A knob or slider linked as a display's backlight source lights it from halfway along its range,
  on the LCD and the Pixel Display. It lit it at 0.5 of the control's own number, so a knob from 0
  to 127 switched it on at 1. A switch or a button works as before.
- `ce.components.lcd.layout` and `ce.components.pixel.layout` show a layout by its number or its
  name, as a soft key does, and `read(t, "layout")` gives the number of the one showing. Nothing is
  written to the panel.
- An LCD Display's zones have a name, in a new Name column of the zone table, and scripts reach
  them by it: `zoneText`, `zoneLabel`, `zoneShow`, `zoneAt`, `zoneSource` and `zoneKind` on
  `ce.components.lcd`, and `read(t, "zoneText")` and the like. A name reaches every zone carrying
  it on every layout, in any case. `zoneAt("Screen", "Cutoff", {row = 2, col = {1, 8}})` moves a
  zone; `zoneSource("Screen", "Cutoff", "Resonance")` links one to a control by its name.
- A Pixel Display's element names that differ only in case are one name to `read`, as they always
  were to the commands; `read(t, "text")` listed both spellings.
- The Arpeggiator's "Random" pattern plays a note at random each step, and "As played" plays a
  linked Chord Pad's or the MIDI input's notes in the order they were pressed. Both played low to
  high, exactly as "Up". The playhead shows the note a random step played.
- `ce.components.arp.rate` takes 0.1 to 40 steps a second, as the inspector does; past it, the
  nearest end with a console warning the first time. It took 0.01 to 200, and played nothing slower
  than 0.1 and skipped steps above about 60.
- `ce.components.arp.octaves` takes 1 to 4, as the inspector does; 5 and 6 were stored and played
  as 4.
- `ce.components.arp.gate` takes 0.05 to 1, as the inspector does; 0 played a 10 ms blip.
- `ce.components.arp.swing` takes 0 to 1, as the inspector does; a negative swing played straight.
  `ce.components.arp.swingSource` sets whose swing a synced arp plays, the Transport's or its own,
  as the inspector's "Swing from" does: on a synced arp `swing()` did nothing, and no script could
  change that.
- `ce.components.arp.phase` moves the arp to a point in its sequence: a running one at once, a
  stopped one where it starts. `read(t, "phase")` gives where it is now. It wrote a number the
  preview read only when it opened, so a running arp never moved and `read` gave the number back.
- `read(t, "mute")` on the Arpeggiator gives the muted steps counted from 1, as `mute()` takes them,
  and `read(t, "mute", 3)` whether step 3 is muted. It gave them counted from 0, and the list's
  third entry.
- The Arpeggiator's own chord: `degree` counts from 1, as `ce.music.degreeChord` does and as the
  inspector now shows it, up to the scale's own length (5 on a pentatonic, where 6 and 7 played as
  5); `key` takes a note's name, `key("Arp", "F#")`, and a number goes round the octave, 12 is C (it
  was B). `followPanelKey(t, true)`, on every component that has it, takes the panel's key at once
  as the inspector's toggle does; it waited for the panel's next key change.
- A component's link that is refused (`ce.components.arp.link`, `meter.source`, `lcd.valueSource`
  and the six others) says so in the console as every other command does:
  `arp Arp: link("Knob") — refused, nothing changed. "Knob" is not a Chord Pad.`
- The Arpeggiator's `euclidPulses` takes 0 to the rhythm's steps, as the inspector does; 20 on 8 steps
  was stored and sounded every step. `euclidRotate` goes round the steps, -1 the last, as the
  rhythm always did; it took -32 to 32 and stopped there.
- `ce.components.pixel.show` with no third argument hides an element that stores no `visible`, as
  it is drawn shown; the first call wrote the shown it already was and nothing hid. `read` answers
  true for such an element's `show` and false for its `blink`, where it gave nil.
- `ce.components.pixel.x`, `y`, `w` and `h` say in the console when a number past their range was
  used as its nearest end, and why a call was refused (`"big" is not a number.`), as every other
  number command does; both were silent.
- `ce.components.pixel.kind` and `ce.components.pixel.source` set what an element is and which
  control it shows, by the element's name, as `lcd.zoneKind` and `lcd.zoneSource` do for a zone:
  `pixel.source("Screen", "Cutoff", "Resonance")`. Only the inspector could set either.
- `ce.components.pixel.gamma` takes 0.2 to 4 and `transitionMs` 0 to 2000, as the inspector does:
  a gamma of 0.1 was stored and drawn as 0.2, and a transition up to 5000 ms could be set that the
  inspector could not show.
- A Meter's reading and caption are Labels of their own, as a knob's name and value are, and a
  script addresses them as Labels: `ce.components.meter` no longer has `label()`,
  `labelPosition()` or `showValue()`.
- `ce.components.chordpad.key` takes a note's name, `key("ChordPad", "Eb")`, and a number goes round
  the octave, 14 is D, as the Arpeggiator's does; 12 and above were stored as 11, B.
- `ce.components.noteribbon.key` reads the same way, and `bendRange` takes whole semitones, as the
  strip plays it; a fraction was stored and played rounded.
- `ce.components.drumpads.gate` takes 5 to 2000 ms, whole, as the pads play it and the inspector
  offers it; 1 was played as 5 and 5000 as 2000. `rollDelay` and `flamMs` take whole milliseconds.
- `ce.components.transport` takes the clock's own ranges: a tempo of 20 to 300, a swing of 0 to 1,
  a loop from bar 1 to 999 and 0.25 to 64 bars long, a count-in of 0 to 8 bars. A script could set
  400, a negative swing, 9999 bars and a 16-bar count-in, and the clock played 300, straight, 999,
  64 and 8; `loopBars` took whole bars only, where the inspector takes quarters.
- `ce.panel` says what it did not do. `create` and `find` read a type in any case ("knob"); a
  container that is not there, or not a container, refuses `create` and `clone` (the control was
  made at the top level with an error said); a place or size that is not a number is said, and the
  control keeps its own; one name given to `align` and the others is a list of one (it was read
  letter by letter); too few controls, a negative radius, an option that is not a number, and a
  name or snapshot left out are each refused or said, where they did nothing without a word.
- `ce.components.envelope.preset` gives the envelope the preset's shape, as the inspector's Preset
  does; it wrote the name and left the shape. A point moved with `pointX`, and a Router curve point
  with `curveX`, stays between its neighbours, the first at 0 and the last at 1, as a drag keeps
  it; `loopStart` and `loopEnd` count from 1 to the points there are (0 was stored as -1).
- `ce.components.turing.phase` moves a running Turing Machine, as the arp's does, and `read` gives
  where it is; a change to its steps, by `step()` or the inspector, starts the running register from
  them, where a register that had mutated went on without them. Its `length` starts at 2, as it plays.
- A script that moves a source (`ce.components.macro.value`, `ribbon.value`, `crossfader.mix`,
  `joystick.move`, `timbre.move`, `constellation.probe`, a Mod Matrix cell, an Envelope point) now
  sends the new values to the parameters bound to it, as a drag does. It moved what was drawn and
  sent nothing.
- `ce.components.orbit.phase` and `ce.components.looper.phase` move a running Orbit or Looper, as the
  arp's does, and `read` gives where it is. The Orbit's and the Looper's `bars`, and the
  Constellation's, take quarters from 0.25, as they play; the Orbit's `nodeDepth` takes 0 to 1 and
  the Constellation's `blend` 0.5 to 16, where values outside were taken and played as the nearest.
- `ce.components.kinetic.launch` and `velocity` throw a running ball again, where it went on as it
  was. Its `gravity` takes 0 to 4 and `bounce` 0 to 1, as the ball plays them: an upward pull played
  as none, and a bounce above 1 as 1.
- `ce.music.name` refuses what is not a number, and `ce.music.number` what is not a note name, each
  with a console error, in the panel window and the plug-in alike. A name given to `name` stopped a
  Lua or Python script with an error and gave "undefinedNaN" in JavaScript; `number` gave nothing
  without a word.
- `ce.components.constraint.member` keeps the Constraint's rule, as a drag does: the other members
  move. It set the one member and left the others, so members that should add up to 1 did not.
  `ce.components.timbre.power` takes 0.5 to 16, as the pad blends it.
- `ce.components.recorder.store` refuses a slot past 8, where it answered true and stored nothing;
  `quantize` reads a key by its name ("F#") and a scale in any case, and refuses a grid written as
  text, where "1/16" was one division of the loop and a key's name was C; and its take commands say
  why they did nothing when there is no take, or while it records.
- `ce.image` and `ce.text` tell a name that is no control so, where they said it had no image
  layer or no Text section; `ce.image.asset()`, `ce.text.font()` and `ce.image.load()` with nothing
  to look up, and `ce.image.set` with neither a picture nor an option, say so; and
  `ce.image.assets` and `ce.text.fonts` apply both of their filters together.
- The Zone Splitter, Phrase Sequencer, Harmoniser and Setlist commands refuse a number that is not
  one, and say what they take: a Zone Splitter transpose of "x" was -48 and a split point of "x" its
  lowest note. A preset's notes are read as notes ("C2") and put lowest first. The Phrase and the
  Harmoniser take a key by its name ("D"), and the Phrase's commands answer true when they work.
- `ce.components.matrix.cell` takes 0 to 1 while the matrix is not bipolar, as a drag does; -0.5
  was stored and sent.
- `ce.ui` says what it did not do: a message, an id, a question or text to copy left out is refused
  with a console error, and a kind or a duration that is not one is the default, said once.
- `ce.midi`'s encoding helpers, `to7bit` to `fromSigned`, answer nothing and say why for a value
  that does not fit, where they gave a wrong number without a word: `to14bit(20000)` gave msb 28 and
  lsb 32, `nibblize({300})` split 300, `toSigned(-200, 8)` gave 56, `denibblize` took an odd count of
  halves, and `to7bit` read any order but "msb" as "lsb". A number may be text that is one, and
  `from7bit` reads hex text. `toAscii` refuses a character outside ASCII, and cuts text longer than
  its length to it, saying so once.
- `ce.music.degreeChord` says once when its step or size is not a number and the default was used,
  in every language; `null` was step 0 in JavaScript and 1 in Lua. `ce.music.arp` with no pattern is
  refused with an empty list, where it played "up" with a warning.
- `ce.storage.saveSetting` refuses a name or a value left out, where it saved under "" or saved
  nothing and answered true; `loadSetting` and `forget` refuse a name left out. `decodeJson` says when
  text is not JSON (Python read NaN and Infinity, which no other language does), and `encodeJson`
  says once when it cannot use an indent: one that is not a number, or is below 0, is one line, and
  one above 10 is 10, in every language.
- `set()` refuses a value left out, and a Knob's, a Slider's, a Number's or a Range's value, or a
  `.normalizedValue`, that is not a number; text that is a number is read as one. A knob set to "x"
  stored "x". A control bound to a device parameter is read by its binding, as before, which takes a
  choice by its name. A colour property left out says so in a colour's words, as it did.
- `on`, `watch`, `compute`, `intercept` and `defineAction` say so when the event, path or name, or
  the function, is left out, where they set nothing up without a word; in Lua they stopped the
  script. `on` with no target listens to every control in the plug-in's JavaScript too.
- `ce.device.parameter` and `read` say when no id is given; `parameters` and `ports` refuse a value
  that is not a table of options, where `ports("in")` listed every port; `ports` says once of a
  direction that is not "in" or "out"; `setTiming` refuses a name the profile has no timing for,
  where it stored one that nothing reads, and takes a name in any case; and in the plug-in a name left
  out of `setTiming` or `setVariable` is refused, where "nil" was stored. `bind` to an id nothing
  knows yet is a warning in the console, where it was a plain line.
- A component command that refuses a colour says so as its other refusals do, the call as written:
  `drumpads Kit: colour(3, "redd") — refused, nothing changed. In pad 3, "redd" is not a colour …`,
  where it named the call as `set()` does. The Zone Splitter, Phrase Sequencer, Recorder, Harmoniser
  and Setlist name a refused call as written too, `recorder Rec: store(9)`, where they printed their
  own arguments as JSON (`store {"slot":9}`).
- `ce.components.orbit.nodeOutput` sets what a satellite sends, its height, its place across, a sine
  of its angle or its radius, and `nodeInvert` turns it upside down; only the inspector could.
- In the plug-in, a control bound to a host parameter takes a choice by its name, in any case, and a
  switch by "on" or "off", as the editor does; other text is refused in the console, where it was
  sent as 0.
- A script's `onZone` hears a Meter's reading cross from one colour band to the next when a route
  or a linked control moves it. The event was raised while the Preview was drawing, where the panel
  runtime may not write its state: the page logged an error and the handler was never called. The
  Envelope's `onStage` and the Constellation's `onRecall` were raised the same way and are fixed
  with it.
- A Number or Range set to Display ignores the arrow, Home, End and Page keys in its value field, as
  it already ignored typing. ArrowUp moved the number and sent it.

**A script on a control inside a container now runs in the exported plug-in.** It ran in the
editor and was left out of the plug-in: not loaded, its modules not built in, its TypeScript not
compiled. Scripts on top-level controls and panel scripts were never affected.

**SH-201 LFO Tempo Sync is ON at 0.** The MIDI Implementation lists its switch as ON, OFF, unlike
every other switch, and the profile had it the other way round. To be confirmed on the synth.
Switches also go out as the values their profile names from the editor's own engine and are read
back that way in the exported player: it sent 127 for every ON (the SH-201 takes 1) and read any
non-zero value as ON. An SH-201 tone parameter's name now leaves out Upper or Lower ("Filter Env
Depth"); its group still says which tone.

**A panel with many scripts answers a click at once, and a double-click on a stepper resets.**
Every script re-checked its approval before running, and each check rebuilt a fingerprint of all of
the panel's scripts, so an event cost one fingerprint per script. On the GAIA panel (232 scripts)
that was about half a second of main thread per click in Preview, and two quick presses on a
stepper's − or + arrived as two steps instead of a reset. The check is reused within one task, and
rebuilt whenever the panel, a script document or the installed extensions change. A double-click is
also timed by when the presses happened, not when they were handled.

**A panel's scripts are approved once.** On a panel whose script names sort differently in the
locale than letter by letter (the GAIA panel's do: `gaia_tone_copy`, `gaia_tone1_copy_click`), the
approval lapsed the moment the first script started. The script sandbox changes how text is
compared when it starts, and the approval was a fingerprint of the scripts in that order. The
scripts were reset and the panel asked to be approved again. The order no longer depends on the
locale.

**The SH-201's startup read completes.** It asks for the whole temporary patch, which the synth
answers as 22 blocks, and it waited for a collection no block belonged to, so it always timed out.
The blocks are now that collection, and a request for one of them is still answered by its own
block. A second whole-patch request waits for its own answer instead of being resolved by the first
block of it.

**The SH-201 is read whole when it connects.** Its profile now has a startup read — the whole
temporary patch, then System Common — so the editor offers to read the synth when an SH-201 panel
is open, and the exported player reads it on its own. Before, the startup pull was the profile's
first request alone, the editor never offered a read, and the system settings were never read.

**A Tabbed Container bound to a parameter follows the synth.** Its page was a bindable port in one
direction: choosing a page sent it, and the synth reporting the same parameter changed nothing, in
the editor or the exported plug-in. The page now turns, by its number or by a label that names the
choice, so a panel whose pages are the synth's parts shows the part the synth is on.

**An arpeggio grid can be set to edit a synth's pattern.** Which synth's user pattern a grid reads
and sends (GAIA SH-01 or SH-201) could only be set by a panel generator. It is on the grid's Device
tab now, under Arpeggio Pattern, with the End Step binding the transfer needs. It is the copy's own
setting: it does not make the copy an edited one, an update from the library keeps it, and Save to
library does not pass it on.

**A shared panel brings its library components.** File → Share Panel carried images, fonts and
icons, not the library packages its custom components were placed from, so on another computer every
copy said "Not in this library" until the library file was sent and imported too. The package now
carries each version a copy was placed from, and opening it adds the ones your library lacks. One
you already have under the same name and version, with another design, is kept.

**Control sets: choose what a set changes, and find one without scrolling.** Applying a set
restyled every control and the panel's background and material at once. A window now asks what
should change: the background, the material, each kind of control on the panel, or only the
selected controls. Settings → Control Sets is laid out in three columns, with the preview always in
sight, and its Library shows each set by its knob, slider, button or switch, grouped and filtered by
style. A built-in set can be changed: the first change makes it your own copy. Seven sets are no
longer offered (Walnut, Kiln, Arcade, Saddle & Brass, Field, Atlas and Spool): a panel or a control
that uses one keeps its look, and its starter panel is no longer installed.

**A custom component's Pointer, Keyboard, Wheel and Snap switches work.** Every behaviour in
Forger (components) has them, and nothing read them: a knob with Wheel off turned on the wheel on the
panel, in the designer's Preview and in an exported plug-in. They apply in all three now. A new
slider or dial starts with Wheel on, a button, toggle or pad with it off, and the GAIA, AN1x and
SH-201 panels say Wheel on, so they turn as before. A component you made earlier with Wheel off
stops taking the wheel: turn on its Wheel chip (Interact tab, Input, beside the behaviour) if it
should.

## What you get

- **A simulated device, for a panel without its synth.** Choose **Simulated device** as a device's
  output (Settings → MIDI, or Ports) and it answers from the profile: it keeps what the controls
  send, sends the patch back when the panel asks for it, and answers **Test**. For profiles with
  Roland-style addresses (GAIA SH-01, SH-201); other profiles get identity only. It makes no sound
  and is not a check of the profile against the instrument. **Internal cables 1–4** connect
  devices inside CONspire; other programs cannot see them (on Windows, loopMIDI still does that).
  The SH-201 profile now describes the synth's identity, so **Test** can recognise it, and its
  42 offset parameters read what the synth's display reads: Coarse Tune −36…+36 rather than
  28…100, depths −63…+63, Keyfollow −200…+200, Master Tune in cents. Every block of an SH-201
  patch has a request of its own, so a script's `requestDump("upperToneDump")` is sent and
  answered; for 21 of the 23 blocks there was no request to send.
- **An SH-201 panel to learn the editor from.** `Roland SH-201.conspire` is the whole synth — both
  tones, the patch's settings, the arpeggiator, the effects and the system settings — built the way
  the editor builds by hand: four library components placed as linked copies, one binding per
  control, sections named after the front panel, both tones on the panel at once (Upper above
  Lower) with the synth's Keyboard Part in the header, no scripts. Under the tones, Patch holds what
  they share: its name, level, balance, keyboard mode and split, the controllers' assignments,
  ARPEGGIO, DELAY, REVERB, and the user arpeggio pattern on the GAIA's grid, set to the SH-201,
  whose READ PATTERN and SEND PATTERN move its 528 parameters to and from the synth. System, last,
  is every System Common setting, MIDI's TX EDIT among them. Its
  notepad has a tutorial that takes it from the GAIA panel's look to the instrument's own — a
  reference photo in Viewer, colours on many controls at once, the knob redesigned once and
  updated on all its copies, new sections with Ctrl+G — and `Roland SH-201 (hardware look).conspire`
  is where it ends up. Bring your own photo of the instrument; none is included. The silver
  sections there wear a transparent metallic overlay, a brushed-metal texture tiled over the fill
  with the Overlay blend; `Roland SH-201 brushed metal.png` beside the panels is that texture, made
  for the panel and free to use, and the tutorial shows how to add it.
- **A first-panel walkthrough** in Help, with binding status explaining missing MIDI settings,
  Dry Run and Preview. The status bar opens Ports; Ports configures the panel's named devices
  and reports the actual send result. Changing ports preserves its profile and parameter values.
  Ports, Routes and Snapshots now render their tools instead of remaining on “Loading…”.
  The toolbar's Bind action now adopts the parameter's range and value type, so a new knob
  controls the full MIDI range. Unmapped devices explain where to assign a profile.
- **Incoming DAW MIDI for panel scripts**, with the plugin window open or closed. Host note-on
  and note-off have been exercised through Lua, JavaScript and TypeScript in a real VST3 host.
  The host bus currently enters as `mainSynth`; processing is asynchronous control scripting,
  and individual DAWs/plugin formats determine which MIDI and SysEx messages they deliver.
- **Panel designer** — 50 component types, seven scripting languages, a device-profile designer.
- **A whole editor from a device profile** — File → New Panel from Device Profile builds one bound
  control per parameter, grouped, with the real range, choices and label read off the profile. The
  GAIA profile's 793 parameters become 1624 controls in a second.
- **Plugin export** to VST3, CLAP and LV2, with or without a compiler. A standalone
  player is a development build target, not a packaged per-panel export option.
- **Total Recall** — a reopened project puts the whole saved patch back on the synth, not just on
  the screen: the session stores a full device dump beside the automation values, and a restore
  sends the dump first and the values after. The exported plugin asks once, with the device's name
  in the question, and remembers the answer; the panel author sets the default (Export tab →
  Hardware Restore). If you bake a preset librarian bank into the export (Export tab → Programs),
  the DAW also gets a named program menu it can automate between. This has never been run against
  real hardware — see below.
- **Scripting toolchains** managed in-app (Settings → Scripting Toolchains). Lua, JavaScript and
  TypeScript need nothing. Python, C++, C# and Java download a toolchain on first use; C# and Java
  are large (~230 MB and ~195 MB) and entirely optional.
- **Pictures of the design.** File → Export Picture... saves the panel or the selection as a PNG,
  at 1× to 4×, or one control as a filmstrip of its values for other programs and plug-in
  frameworks.
- **Work is not lost on the way out.** Closing CONspire with unsaved panels, device profiles or
  CTRL49 screens asks first. A new device profile is saved as a file of your own, and CTRL49
  screens are saved and opened from the File menu.
- **Accessibility checks.** The dock's **Access** tool lists controls a screen reader cannot tell
  apart or names only by an id, with a field to name each, and measures every text's contrast
  against what is drawn behind it, at WCAG AA. Preview, the player and the exported plug-in now
  read out a control's caption instead of "<name> preview".
- **Text styles.** Name a text's type once — *Section heading*, *Caption* — in the Text tool's Style
  bar, and change it once for every text that uses it, in one undo step.

## Known limits, stated rather than discovered

- **Nothing here has been tested against a real synth.** The MIDI the profiles generate is derived
  from published implementation charts and cross-checked in tests, but no message in this build has
  reached hardware. If you have the synth a profile names, you are the first — please report what
  actually happened.
- **Some components cannot be automated from a host, on purpose.** All fifty component types are
  now ruled: 24 export plugin parameters and 26 decline with a stated reason — a meter and a display
  are outputs, note emitters hold no scalar to sweep, a matrix and an envelope have a variable
  number of cells against a parameter list that has to be fixed. `docs/known-issues.md` gives the
  reason for each. If you expect to automate something and cannot, that is worth reporting.
- **Update check, off by default.** Help → Check for Updates asks GitHub whether a newer release
  exists, and Settings → General can make it happen once per launch. It is off out of the box
  because the request tells GitHub this machine's IP address — choosing the menu item is the
  consent. There is no in-app installer: it tells you and links the release page.
- **No current editor manual.** Help → Documentation carries the scripting manual, cookbook,
  getting-started, these notes and the known-issues list, all searchable. What it does not carry is
  a manual for the editor itself: the one in the repository describes an editor two refactors ago,
  so shipping it would be worse than the gap. Help → Keyboard Shortcuts and the hint on every
  property are what the editor documents about itself today.
- **Share panels with File → Share Panel...** The `.conspirepkg` includes the backdrop, panel
  textures, nested component/part artwork and referenced text fonts. Open Shared Panel and Save
  create an editable copy. A Windows walkthrough verified the native dialogs, embedded SVG
  background, reopen, Save and restart; malformed packages now show an error and preserve the
  current panel. Missing files are reported. Arbitrary files read by scripts are not packaged.
- **AU is absent** (it needs the macOS port) and **AAX and VST2** are not planned — AAX needs Avid's
  SDK and PACE signing, and VST2 licensing closed in 2018.

## Bringing a Ctrlr panel across

**File → New Panel from Ctrlr Panel...** opens a Ctrlr panel as a new panel — a `.panel`, a
`.bpanelz` or `.bpanel`, or a program Ctrlr exported, which carries its panel inside it. Its
modulators become a new device profile, saved with your others, and its controls are placed where
they were and bound to it: inside their groups and tabs, on their layers, with their captions, and
drawn from the panel's own picture strips when the file carries them. The same is on the command
line for a checkout, report only by default: `node tools/scripts/ctrlr-import.mjs <your.panel>`,
with `--profile out.json`, `--panel out.conspire` and `--verify`, or `--corpus <folder>`.

It has been run on 482 public community panels, John Goodland's among them: every one reads, 94% of
the controls that send MIDI themselves become parameters, and each of those sends the bytes Ctrlr
sends, checked value by value against a port of Ctrlr's own code — 2.5 million values, none
different.

Many panels send a control's MIDI from Lua. Each such control is run, in a sandbox (no files, no
programs, nothing loaded from disk), through every value it can take, and what it sends becomes a
parameter where the bytes follow from it — checked to send exactly what the Lua sent, value for
value. Over the same panels that is 5,414 of 18,971 such controls; one whose Lua also reads other
controls is learned with them as the panel loads, and the notes say which. Real Ctrlr was then run
over the same panels, sandboxed, moving each of those controls: for 4,233 of the 4,238 learned
parameters it could compare, Ctrlr sends exactly the same bytes. Two things it will not
do: guess at a message it cannot express (those controls are named in the panel's notes with the
reason), and translate Lua (the methods go into the notes as text; what they do besides sending a
control's value does not run yet). The bytes have not yet been played to a synth; if you have one a
panel was made for, that is the check worth sending.

## Reporting something

Open an issue with the panel (if you can share it), what you expected, and what happened. Crashes:
say what you were doing. Wrong MIDI: the synth, the parameter, and what the synth did.

The QA sheets in `CE/qa/` are a fast way to find rendering problems — open one, look for a blank
cell or a control that overlaps its neighbour. Each carries a note explaining how to read it.

## Licence

AGPL-3.0. Exported panels link JUCE and inherit the obligation; the app states this in **About** and
on the **Export** tab.
