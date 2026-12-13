# A Hover state for every control

*Proposal, 2026-12-02; checked in Preview and built, 2026-12-08 (see [As built](#as-built-2026-12-08)).*
The owner, on the exploratory run's finding that a Group has no Hover state: "Shouldn't those have a
hover state? Keep this as the next assignment."

## What was found

An animation that plays on a state (a transition, a loop while in a state, a sequence) plays on the
control's own **States**: a state is a condition over the control's signals (`when: { hover: true }`)
and what it changes (`patches`), and the runtime reports a control's active states by evaluating them
(`interactionRuntime.js evaluateState`). A control with no States section has no active states,
whatever the pointer does.

44 of the 58 control types have none (2026-12-02, `createControl(type)._children.States`):

> Background, Label, CustomComponent, Container, Group, Image, LcdDisplay, PixelDisplay, Macro,
> Constellation, Timbre, Router, Turing, Looper, ChordPad, Arp, NoteRibbon, DrumPads, Phrase, Setlist,
> Harmoniser, Recorder, SplitZone, Panic, Transport, Constraint, Kinetic, Orbit, Ribbon, Numpad,
> Crossfader, VectorJoystick, Matrix, Envelope, Keyboard, StepSequencer, TabContainer, ScrollArea,
> ProgressBar, PitchWheel, ModWheel, Shape, Meter, TestBox

So on any of these:

- a hover animation never plays, on the control or with the pointer over a child inside it;
- a sequence never plays at all, since a sequence is started by entering a state;
- Finish the round, Glide back and Play backwards, which answer a state ending, have nothing to
  answer.

The Animation tab does say so ("“hover” is not a state of Group_…: a trigger only matches the
control's own States", with the state chip marked), so nothing fails silently; the author simply
cannot have it. The fourteen types that have states (the buttons, the choice group, the combobox and
listbox, the slider and knob, number and range, the custom component's own) start with Hover,
Pressed, Focused, Disabled and the like, each with `when` and a `priority` order.

## What it would take

1. **Decide which states each type gets.** Hover at least; Pressed and Focused where the control
   takes a press or the keys (a drum pad, a keyboard, a matrix cell); Disabled wherever a control can
   be switched off (`Core.enabled`). A state with empty `patches` changes nothing on its own: it only
   gives animations something to play on, so adding one cannot change how any panel looks.
2. **Check that Preview reports the signal.** The preview surface sets `hover` on a control's
   session from its own pointer handlers (`editor/PanelPreviewSurface.svelte`, `patchControlSession`);
   whether it does so for a Group, a Label or a Meter, and for an ancestor while the pointer is over
   a child, has not been checked. CSS's answer is that a container is hovered while any of its
   children is; the knob inside a group should not end the group's hover.
3. **Older files.** A saved control is a difference from its type's defaults, and serialization strips
   values equal to them; adding a States section to a type's defaults changes what an older file
   reads back as, which is why a new default section must change nothing (empty patches). The same
   question was answered for the Animations section on 2026-12-02 (every type but the internal TestBox
   now starts with one): check it holds for States too, including `priority`.
4. **The tab.** Once a type has states, its trigger chips list them, the unknown-state warning stops,
   and the follow-up questions apply.
5. **Tests.** `stateMotion.test.js` and the browser checks exercise hover on knobs and buttons only;
   a hover on a group, a label, a meter and a keyboard, with the pointer on the control and over a
   child, belongs in a check of its own (the exploratory run's harness, S2 and S15, measured it).

## Prompt for Claude Code

```
Read CLAUDE.md, then docs/design/hover-for-every-control.md. Work on claude/new-session-9v4p0l.
Give every control type that has no States a Hover state (and Pressed, Focused, Disabled where the
control takes them), each changing nothing on its own, so hover animations and sequences play on
groups, containers, labels, images, meters, keyboards and the rest. Check first that Preview reports
hover for those types, and for a container while the pointer is over a child; bring me the list of
states per type before building it. Verify locally (npm run test:all, npm run build, npm run
test:browser, npm run test:component-behavior), commit in the repo's voice, ask before widening CI.
```

## As built, 2026-12-08

### What Preview reports

Measured first, with a real mouse and the keys over each of the 44 types in Preview (a probe outside
the repo; the browser check below keeps the part that matters):

- **Hover and Pressed**: every type reports both, entering and leaving cleanly, except the still ones
  — Label, Image, Background, Shape (and the TestBox) — which Preview folds into the ground, a still
  picture the pointer passes through. Held live (as an animation that plays holds them), they report
  both like the rest. A bare Custom component reports Pressed only once it has a behaviour.
- **A container with a child**: Group, Container, Tab container and Scroll area, each with a toggle, a
  label and a meter inside, Child Clicks on and off. The container stays hovered while the pointer is
  over the child and loses it only when the pointer leaves the container, as CSS has it. A press on
  the child presses the child only; with Child Clicks off the container takes the press.
- **Focused**: every type takes it from the keys but the four containers, whose Mouse section says
  Focusable off.
- **Dragging**: only the Envelope (a point), the Macro (its knob) and the Looper (a lane) report it.
  The XY pad, the wheels and the rest hold Pressed through the drag.
- **Disabled**: Core's Enabled off ends hover, and the state's `disabled` signal is read from it for
  any control (`interactionRuntime.js resolveInteractionContext`).

### What each type starts with

Quiet states, each answering one signal and changing nothing (`createQuietStates`,
`models/interactionDefaults.js`; the table is `QUIET_STATES_BY_TYPE`, `models/componentTypes.js`).
Priority hover, focused, dragging, pressed, disabled, later winning.

| Types | States |
|---|---|
| Label, Image, Background, Shape, Meter, Progress bar | Hover, Pressed, Disabled |
| LCD, Pixel display, Group, Container, Tab container, Scroll area, Menu Bar, and 27 performance controls | Hover, Pressed, Focused, Disabled |
| Envelope, Macro, Looper | Hover, Pressed, Dragging, Focused, Disabled |
| Custom component, TestBox | none |

**The Menu Bar (2026-12-09)** came in with the merge of main after this was built, with neither a
States nor an Animations section, and was given both. Measured in Preview the same way: Hover over a
title, Pressed while it is held, Focused when Tab reaches it (the bar is a `menubar` with a Tab stop of
its own). Two things it does that the rest do not. Hover ends when the pointer moves into an open
menu, which is drawn over the panel rather than inside the bar. And when Escape closed a menu, the
browser's focus went back to the bar but Preview did not report Focused until the bar was tabbed to
again; left as found then. It had no animation presets of its own: it came after the Components
showcase that made every other type's.

**Answered, 2026-12-10.** Both. The Focused state was lost wherever the bar was reached without a Tab:
the keys a bar takes (Left, Right, Home, End, Enter, Escape) are taken by the surface on the way in, and
every key while its menu is open by the menu, so none reached the code that notes the keyboard as the
last thing used. A bar the pointer had been on and the keys then worked was never Focused, and a menu
the pointer opened and Escape closed gave the keyboard back to a bar that said nothing of it. Both paths
now say so, as a key on any control does (`PanelPreviewSurface.svelte`, `keyboardOn`; `ScriptMenu.svelte`,
`onkeyboardback`); `browser-checks/playerMenuBar.mjs` checks each, and each fails on the code before. And
it has presets of its own, the showcase's forty-eighth part: `docs/design/component-presets.md`, The Menu
Bar.

A container's Pressed is its own press, as Preview reports it (the owner's call): were it also on
while a child is held, an animation on a group's press would play on every knob turned inside it.

**Not the Custom component.** It was on the proposed list and came off in the building: a
component's states are its author's, made in its Designer and carried in its package. Given four by
default, every linked copy of every package read back as edited — the Roland SH-201's components
stopped matching their packages — and updating a copy from its package would have stopped. It starts
with an empty section, as before.

### The fold, and the runtime

A States section used to mark a control as able to change (`sceneryModel.js` DYNAMIC_SECTIONS), so
giving a Label one would have kept every legend on a big panel live; the GAIA folds 216. It now counts
only for what it holds, as the Animations section has since 2026-12-02 (`utils/quietStates.js`): quiet
states fold like Text, and a state that changes how the control looks keeps that control live, per
control. The scenery image passes them over the same way (`sceneryCompile.js`). A hover animation
keeps a Label live through `animationsPlay`, as before — and a live Label takes the pointer, so one
lying over a knob takes the knob's hover. That is the author's choice when they give it one.

`resolveInteractiveControl` copies a control to lay its states on it, and used to skip that only for a
control with no states at all. A quiet state lays nothing, so the fast path now takes a control whose
states change nothing (and has no behaviour, parts, bindings or animations), and still reports its
active states for the Animation tab and the inspector.

### What else changed with it

- A script can now give a Label a state (`ce.panel.define(label, "States", …)` used to answer "has no
  States section"). The fold stays right: the plan is read off the document, so a state that changes
  the Label takes it out of the ground (`test/sceneryScripts.test.js`).
- A hover preset goes on a Label as on a button; the TestBox is the one type a preset that waits on a
  state is refused for (`test/animationPresetLibrary.test.js`).
- QA-03, the states sheet, leaves out the types that start with quiet states: a row of identical cells
  would show nothing (`tools/scripts/qa/sheets/states.mjs`).
- Saving writes none of them, since they equal the default; an older file reads back with them.

Pinned by `test/quietStates.test.js`, and in the browser by `browser-checks/animationFollowUps.mjs`: a
hover loop plays under the real mouse on a Group, a Label, a Meter and a Keyboard and stops when it
leaves, and on the Group the same run goes on while the pointer is over a knob inside it.

### Found on the way, and fixed separately

Preview gave every live control without a Behavior section `role="button"` and a Tab stop
(`previewRoleFor`, `editor/PanelPreviewSurface.svelte`, read a missing section as a trigger): a live
Label, an Image, a Meter or a Progress bar was announced as a button, drawn with a hand cursor, and
stopped on by Tab on the way to the next real control. And `needsImageRole`, written so that a meter
with Screen-reader text is read as an image of that name, never reached one: the button role came
first.

Fixed in the commit after this one (`utils/coreAccessibility.js roleWithNothingToOperate`): the
Background, Label, Image, Shape, Meter and Progress bar get no role and no stop, so a named one is an
`img`; a Group and a Container are a `group`. Left as they were, on purpose: the LCD and the Pixel
display (their edit zones take keys), the Tab container and the Scroll area, and the performance
controls, which have no Behavior section either and take the pointer and the keys. Whether those
should be announced as something better than a button is a question of its own; the Access tool's
`isOperable` does not count them at all, which is the same question from the other side.

A script can still hear a click on a Label or a Meter (`onClick`), as before; what goes is the Tab
stop a keyboard reached one by, which came with the button role nobody asked for. Pinned by
`test/coreAccessibility.test.js` and `browser-checks/animationFollowUps.mjs`, where Tab from a live
Label goes past a Meter to the Keyboard.

**Answered, 2026-12-10.** The performance controls are now a `group` a reader names by its kind
(`performanceKindOf`, beside `roleWithNothingToOperate`): `aria-roledescription` says "piano keyboard",
"XY pad", "drum pads" in place of the role word, so a listener hears "Lead keys, piano keyboard". A
group may take the focus, so each keeps the one Tab stop and the keys it had. Not a role with a value
(`slider`) for the wheels, the strip or the Crossfader, though each holds one: Preview gives them no
value to read, and a slider that says nothing is worse than a group that says what it is. The Panic
stays a button, which it is. The kinds are the library's names for the components.

The Access tool's `isOperable` now counts every control without a Behavior section that is not one of
the eight with nothing to operate, which is what Preview stops on: the performance controls, the LCD
and Pixel displays, the Menu Bar, the Tab container and the Scroll area. Their names are checked as a
knob's are, with their type words added to the ones that say little: the kinds a panel has several of
("Keyboard", "XY pad") by the word alone, the ones it mostly has one of ("Panic", "Transport") only
with a number after it. Pinned by `test/coreAccessibility.test.js` (every type without a Behavior
section is still, a performance control, or one of six with a role of their own, so a new type is
decided rather than a button by default), `test/accessibilityCheck.test.js` and
`browser-checks/animationFollowUps.mjs`, where the Keyboard is a group called a piano keyboard.
