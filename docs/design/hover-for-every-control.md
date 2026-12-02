# A Hover state for every control — the next assignment

*Proposal, 2026-12-02; nothing built.* The owner, on the exploratory run's finding that a Group has no
Hover state: "Shouldn't those have a hover state? Keep this as the next assignment."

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
