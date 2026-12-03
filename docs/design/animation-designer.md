# The Animation Designer

Status: **proposal, 2026-11-24. Nothing here is built.** Worked out with the owner over one session,
from two demo recordings of an earlier program to a mockup on a Design canvas (private to the owner:
https://claude.ai/artifact/KyDXe2GUJGeHdeue2pfUv3, seven boards). The decisions below were the
owner's, in that session; the rest is a proposal to be argued with. Read
[`animation-tab-design.md`](animation-tab-design.md) and
[`animation-overhaul-handoff.md`](animation-overhaul-handoff.md) first: this builds on what they
built and does not replace it.

## Why

Animation in CEditor is real and well tested, and it all belongs to one control. A control's
`Animations` section holds three kinds (`ANIMATION_KINDS` in `utils/animationModel.js`):
`transition` (a state change eased), `keyframes` (a loop of poses, CSS-played) and `sequence`
(tracks on a time axis, played by anime.js). They are edited in the dock's Animation tab, which
opens 420 px tall under the canvas. Three things follow from that, and the owner's examples showed
each of them.

1. **Nothing spans controls.** A sequence animates the parts of its own control. A panel intro, an
   idle loop, or the "demo mode" in [`product-ideas.md`](product-ideas.md) ("the program plays
   itself… panel animating") cannot be made.
2. **The dock is too small for timeline work.** The tab's own record says the tab never scrolls,
   seven tracks show before the list does, and the 2026-10-04 redesign dropped the overview
   timeline to make room. That redesign began with the owner calling the tab "quite shitty, not
   user friendly, too small letters".
3. **Text and images move only as whole blocks.** There is no letter-by-letter effect (typewriter,
   explode), no scrolling tiled image, and no wipe. The only scrolling text and waves are the
   dot-matrix Display's presets (`wave`, `scanner`, `rain`, `starfield`, `spinner`, `plasma` in
   `sections/DisplayEditor.svelte`).

The examples. A knob whose label swaps between its name and its value five ways — a crossfade on
press, the name typed back in on release with its letters arriving pale and turning red, a vertical
roll on hover in and out, a peek on resting hover, a horizontal push on press and release. And a
label, "Wave", over a chrome gradient with a sine wave behind and in front of the text. The owner
explained how the earlier program did it: the wave was **one short single-colour image, tiled,
tinted on the fly, scrolled in any direction, in front of or behind the text, several at once**;
the text was **real text**, which could fade, move in any direction at any speed and change colour
or gradient, from a large library of effects. Those two sentences are most of this design.

## Decided (2026-11-24, the owner)

| Question | Decision |
|---|---|
| A separate editor? | Yes, a document tab like the others: the **Animation Designer**, beside the Device Profile Designer, the Component Designer and the Behavior Designer. The dock tab stays for quick work on one control. |
| Does the design canvas play animations? | Only under the playhead. It never moves on its own; you cannot edit what will not sit still. |
| Today's transitions, keyframes and sequences | **Separate and as a scene.** They stay on the control, edited in the dock tab as now. The Designer also lists each as a scene of that control, and a panel scene can use one as a clip. One animation, two views, never a copy. |
| Picking a target | It must be easy to pick the control or any part of it: `Knob01 › Background`, `Knob01 › Text › Colour`. |
| Short paths in scripts | Accepted where one exists: `Knob01.Text.colour` beside `Knob01.Text.Fill.colour`. |
| Presets | Users save their own. Applied presets are **linked by default**, as controls follow a control set. |
| Mouse over, exit, press | Through **states**, not a new mouse layer (below). |
| Changing the C++ script runtime | Allowed where new events need it to reach scripts (`onLongPress`, `onFlick`), and beyond that where a step needs it. |
| How the work arrives | Step by step on the working branch, each verified locally, with a draft pull request at the end of each step. |
| The first text effects | Typewriter, explode, roll, push, wipe, crossfade and shimmer, each in and out. More later. |
| The dock tab's preview | Plays when Play is pressed. Loops by nature (While in, patterns) keep running once started. |
| The name for a user's preset | "Animation preset" in the interface, `.ceanim` as a file, because "preset" already means a synth's sound here (HoSTage's Save preset, program banks, `.vstpreset`). |
| How much looping is too much | Measured in step 3 (below); the owner chose **ten moving loops a panel**, a gradient loop counting two, warned about and never refused, with "moving patterns at 30 frames a second" a switch in the Export tab. |

## The model

Five words, one model under both editors.

| Word | What it is | Example |
|---|---|---|
| **Effect** | A recipe with settings, from the library or your own presets. | Typewriter, Roll, Scroll |
| **Clip** | An effect on one target, with a start and a length. | Typewriter on Cutoff › Labels › Title, 1.0 to 2.2 s |
| **Track** | One target: a text, an image layer, a fill, a part, a control. | Wave › Background › Pattern 1 |
| **Scene** | Tracks from any number of controls on one time axis. | Panel opens, 2.4 s |
| **Trigger** | What starts a scene, or what drives its playhead. | Panel opens, a state, an event, a value, the beat, MIDI in, a script |

The library is presets of five **engines**:

| Engine | What it moves | Today |
|---|---|---|
| Text | Real text, whole or split into letters, words or lines, each piece a little after the last: fade, move, scale, turn, colour, gradient. | Whole text only. |
| Pattern | One single-colour image, tinted, tiled and scrolled in any direction, in front of or behind the content. Several at once. | Image layers have a `tile` fit (`BACKGROUND_FITS` in `utils/imageLayers.js`); nothing scrolls them and they are not tinted. |
| Paint | Solid colours, a gradient's stops, angle and position, image fills. | Solid colours fade; a gradient jumps. |
| Move | Position, size, turn and opacity of a part or a whole control. | Works: the paths in `PART_PATH_BUCKETS` (`utils/interactionRuntime.js`). |
| Value-drawn | What the value draws: pointer, arc, ring, fill. Takes over from the value for a moment, then hands back. | Not reachable: 42 renderers draw controls five different ways. |

**Where it is stored.** Per-control animations stay where they are. Panel scenes go at the panel's
root beside `scripts`, `fonts` and `icons` (`utils/panelDocumentSchema.js`) as `animationScenes` —
not `scenes`, which HoSTage already means something by (step 5a says why) — and the
presets a panel uses as `animationPresets`, carried the way `utils/documentFonts.js` carries fonts.
The schema allows unknown keys, so an older CEditor opens such a panel and ignores both; a schema
entry is added when a field earns one, as that file's header asks.

**Who plays it.** The design canvas: never by itself, the playhead poses it. The Designer's stage,
the dock tab's preview and Preview (F5): everything. The exported plug-in and the standalone app:
everything, because the same web code draws it. The plug-in window closed: nothing is drawn, and
value moves from scripts (`ce.anim.to`, `spring`, `envelope`) keep running and keep sending MIDI,
as now.

## Mouse over, exit, press: through states

The question was whether mouse animations need a binding layer of their own. They do not, because
CEditor already has one place that says what the mouse is doing. A state's **When** has seven
switches — Hover, Pressed, Focused, Dragging, Disabled, Checked, Mixed — and an optional rule over
the value (editor manual, chapter 8). Animation adds what states lack: how the control gets there
and what moves while it is there.

Every state gets a **Motion** section on the States tab with three slots:

| Slot | Plays | Stored as |
|---|---|---|
| Entering | when the state starts: mouse over, for Hover | a transition with `trigger.to` the state |
| While in | the whole time the state holds | a keyframes loop with a `stateChange` trigger, which already plays while its To state holds |
| Leaving | when it ends: mouse exit, for Hover | Entering played backwards (`trigger.reverse`, the default), or one of its own with the state in `trigger.from` and `trigger.leaving: true` |

Almost nothing new goes into the file: the same triggers get a place where they make sense. The one
addition is `trigger.leaving`. Building it showed why: the first try stored Leaving as "entering
`default`", and that never fires on a knob, which rests in a state of its own (`ActiveHandleCurrent`)
and so never enters `default` when the pointer leaves. A preset
fills a slot in one click. A scene is for more than one control, and its trigger can be the same
state ("Knob01 enters Hover"). A state with a rule animates a threshold the same way: a state
`Hot`, rule `value > 100`, Entering Flash, While in a glow pulse. The owner's name ↔ value swap is
the Dragging state: Entering pushes the value in, While in follows the knob, Leaving types the name
back.

Gestures with no duration cannot be states: click, double-click, long press, flick, a wheel turn.
They get one slot each, **Plays on**, in an **Events** row under the states.

What does not change: the Interact tab's behaviours (Pointer, Keyboard, Wheel, Snap) and grab areas
turn the mouse into a value, as now. Animation only listens to the states and events they produce.

## Gestures that drive a scene

A scene's clock is time by default. It can instead be the control's value (today's sequences already
follow a value), the pointer's x or y over the control, a drag, or the wheel. The scene maps the
input to its own length ("drag up 0 → 130 px moves the scene 0 → 100 %"), follows it exactly,
smoothly, on a spring or fluidly, and on letting go springs back, stays, or carries on with the
drag's speed. The mockup's example is a cover dragged up to show the controls under it.

Rules:

- A gesture the control already uses is **shared, never taken.** Dragging Knob01 still turns it; a
  scene on that drag follows along, and the editor says so when it is picked.
- A gesture is heard on the part picked, with the same path bar, or on the whole control.
- Wheel gestures need the control's Wheel switch on; it starts off on buttons, toggles and pads.
- Touch and pen give the same gestures as the mouse.
- With reduced motion on, a driven scene still follows the hand. Momentum after a flick does not
  play.

## Picking a target

A target is a path from the control down: control, then section or part, then property. The
sections and parts are the ones CEditor has — Background, Text, Layout, and a knob's Body (housing,
cap, track fill…), Pointer, Ticks and Labels (title, value, unit…), from `SLIDER_SEMANTIC_PARTS` in
`utils/sliderControlPart.js`. The same path is shown everywhere a target appears: the clip's
settings, each track header, the dock tab, the Values tab of the script editor.

Three ways to pick:

- **On the stage.** Hover outlines what is under the pointer and shows its path. Click picks the
  control; double-click goes one level in; Ctrl+click goes straight to the smallest part under the
  pointer; Esc goes one level out; Tab moves to the next part of the same control.
- **The path bar.** `Knob01 ▾ › Text ▾ › Colour ▾`, each step a list of its neighbours, and a field
  that takes a typed path ("knob01 text col").
- **The column browser.** Controls, then parts, then properties. Properties the chosen effect
  cannot drive are greyed with the reason.

Dropping an effect from the library onto the stage lights the part under the pointer with its path.
When the effect could mean more than one thing ("Flash" on a knob: which colour?), it asks once at
the drop.

In scripts the path is written with dots. A **short path** leaves out a step that can only be one
thing: `Knob01.Text.colour` for `Knob01.Text.Fill.colour`. A short path that could name two
properties is refused with a console error listing both, as other `ce.*` arguments are. Renaming a
control updates every scene that targets it.

## Presets

Saved at three sizes, from the Designer's clip settings or the dock tab:

- an **effect**: one clip's settings;
- a **recipe**: several clips on one control (the name ↔ value swap);
- a **scene**: several controls (a ring sweep over any knobs, 0.15 s apart).

The save dialog takes a name, a category and tags; where to keep it (my library, or this panel
only); whether to keep its colours or take the colours of the control it is applied to; and shows
what the targets become. Targets are saved relative to the control: "Cutoff › Labels › Title"
becomes "the control's title label", so the preset goes on any control that has one, and the dialog
says which kinds of control those are. A scene's controls become slots filled when it is applied.

**Linked, as control sets are** (editor manual, "Control sets"). A clip made from a preset follows
it. A setting changed on the clip is an override, marked with the bar and bold label the properties
panel already uses, with Revert beside it. **Apply to preset…** writes the overrides into the
preset, and every clip that follows it changes, in one undo step; **Clear overrides** and **Detach**
work as they do for a control set. Built-in presets are read-only; editing one saves a copy.

The library shows Built-in, Mine and This panel, each card with a preview recorded from the stage.
A panel carries every preset it uses, as it carries its fonts, so the exported plug-in and other
machines play it; opening a panel that carries presets you lack offers to add them to your library.
A preset exports and imports as a file of its own. Deleting a preset leaves each panel that carries
it its own copy.

## Scripting

What exists stays as it is: `ce.anim.to`, `spring`, `envelope`, `stop`, `pause`, `resume`,
`reverse`, `finish` move values and run with the window open or closed; `ce.anim.play(control,
animation)` plays one control's keyframe animation, panel window only.

Proposed:

| Call or event | Runs | Does |
|---|---|---|
| `ce.anim.play(scene [, opts])` | panel window | One argument plays a panel scene; `opts.done(completed)` as `ce.anim.to` has it. The two-argument form is unchanged. |
| `ce.anim.effect(target, effect [, opts])` | panel window | A library effect or a preset, by name, on any target, without a scene. |
| `ce.anim.swap(target, text, effect [, opts])` | panel window | Swaps a text with a transition (roll, push, wipe, crossfade). |
| `ce.anim.pattern(target, opts)` | panel window | A pattern layer's tint, speed and direction, live. |
| `ce.anim.seek(scene, position)` | panel window | Moves a scene's playhead, 0 to 1: a script-driven gesture. |
| `onLongPress(mouse)`, `onFlick(flick)` | panel window | Beside the existing `onClick`, `onDoubleClick`, `onPointerDown/Move/Up`, `onHoverStart/End`, `onWheel`. `flick.direction`, `flick.speed`. |
| Timeline markers | panel window | Call an action registered with `ce.core.action`. |

None of them sends MIDI. With the window closed the drawing calls return false and nothing waits
for later, which is what `ce.anim.play` does today. They are declared in `panelApi.js` and reach
all seven languages through `tools/scripts/gen-script-modules.mjs --write`; on the C++ side that is
the window-closed stub list in the preludes, a regenerated region. The Values tab offers library
effects and presets, each with its preview, for an effect's name, and the path bar for a target.
The scene, effect and path names are the same strings the Designer shows.

## Rules for every effect

1. A visual effect never sends MIDI. Only value moves do, and the editor marks them.
2. Effects on a control stand aside while it is dragged, as transitions already do.
3. Reduced motion is honoured; loops stop while the window is hidden; the frame rate is capped.
   One looping pattern is nothing, ten plug-in windows each with one are not.
4. Every clip shows what it costs to draw — cheap, paint or layout — as the Animation tab's target
   rows already do (`targetCost`).

## Hard, and left out

These need a way of drawing the plug-in does not use, look different in WebView2 and WebKitGTK, or
cost too much in a DAW with many instances open. The route for any of them is the one the 3D part
already takes (`utils/scene3dRender.js`: three.js in the editor only, flat layers in the player):
render in the editor, play images in the plug-in.

- Live GPU effects: glow and bloom, heat haze, liquid distortion, smoke, fire, lit 3D text.
- Pixel filters every frame: animated blur, motion blur, text that warps.
- Text shattered into fragments or particles. Letters flying apart is the Text engine; hundreds of
  shards is a particle renderer.
- One word's outlines morphing into another's.
- Reacting to the sound: nothing sends the plug-in's audio to the panel today.

Two costs that are not exotic but are real. Letter-by-letter effects break kerning, ligatures,
accents and emoji if text is split naively, and break Arabic and Hindi outright: split by grapheme
(`Intl.Segmenter`, unused in `CE/web/src` today), place each piece where the browser's layout put it,
and animate whole words in scripts whose letters join. And value-drawn effects are per drawing
technique, so they come one control family at a time.

## Order of work

Each step is usable on its own, verified locally before it is pushed (`CLAUDE.md`), and run in the
real app under Xvfb where it draws.

1. **Targets and states.** The path bar, the picker and short paths; the Motion slots on the States
   tab and the Events row, over the triggers that exist. No new runtime. Long press and flick as
   events, with `onLongPress` and `onFlick`.
2. **The Text engine and text swaps.** Split, stagger, from → to; typewriter, explode, roll, push,
   wipe, crossfade, shimmer; a label that clips what slides out of it. The name ↔ value swap as a
   recipe on the Dragging state.
3. **Pattern and Paint.** Tinted, tiled, scrolling image layers in front of or behind; gradient
   stops and angle that animate. Check WebKitGTK for each CSS feature used, as `easing.js` already
   does for `linear()`.
4. **Presets.** Save at three sizes, the library, linked with overrides, carried by the panel,
   export and import.
5. **The Animation Designer.** The document tab: library, stage, settings, timeline; panel scenes
   in `scenes`; scene triggers and gesture clocks; the player plays them; `ce.anim.play(scene)`,
   `effect`, `swap`, `pattern`, `seek`, regenerated into the seven preludes.
6. **Value-drawn**, knobs first: a ring sweep that hands back to the value.

## As built: step 1 (2026-11-24)

Built on the working branch, verified as the next paragraph says. What it is, where it lives, and
what building it found.

- **The path bar** (`components/animation/PathBar.svelte`, over `utils/targetPaths.js`) replaced
  the Animation tab's two flat lists, On (every part by its internal name) and Change. Steps are
  the place (Whole control, Background, Text, Channels, a knob's Body, Pointer, Ticks or Labels, or
  a part by its own name), the part in a role group, and the property; a typed search ("text col",
  "cap scale", "Text.colour"); and Browse, the same levels side by side. Results and the browser
  float over the rows below: the dock is too short for them to push. The keyframe kind's Plays on
  uses it too. Target rows read as paths, the stored path kept as their tooltip and `data-path`.
  Nothing stored changed: every entry is built with `buildTarget` from `offeredTargetsFor`.
- **Short paths** in the path bar's search and in scripts' `get`/`set`: the web runtime's
  `resolveModelPath` and its C++ mirror in `PanelValueModel.h` try one only where a path as written
  leads nowhere, and an ambiguous one is refused with its candidates (`get`/`set` say them).
- **Motion on the States tab** (`sections/StateMotionSection.svelte`, `utils/stateMotion.js`):
  Entering, While in and Leaving for the state being edited, each listing what fills it, a chip
  opening that animation in the Animation tab, and New writing one. A new Entering or Leaving
  transition starts out easing the state's own overrides, so it does something at once.
- **The Events row**: click, double-click, long press, flick, wheel up and wheel down, each a
  keyframe animation with `trigger: { type: 'event', event }` (flick: `direction`, `speed`; long
  press: `hold`). `utils/gestureEvents.js` recognises them on the Preview surface, the exported
  player and the Animation tab's stage, and plays them through the same request `ce.anim.play`
  makes. The Animation tab's keyframe trigger has the Event choice with those settings.
- **Script events** `onLongPress(mouse)` (`mouse.held`) and `onFlick(flick)` (`direction`, `speed`,
  `x`, `y`), raised from the Preview and the player. No C++ change was needed: the C++ runtime
  dispatches any event by name and raises no pointer event itself.

Found on the way, and fixed:

- **A sequence never started on a state.** The tab writes trigger states lower-cased (`hover`); the
  runtime reports the States section's keys as written (`Hover`); the sequence player compared them
  as written. Its tests passed lower case on both sides. `keyframeModel.js` now ignores case, as the
  other two players do, with a test on a real knob's states.
- **Leaving needed one new field.** Stored first as "entering `default`", it never fired on a knob,
  which rests in `ActiveHandleCurrent`. `trigger.leaving: true` plays when a state in `from` is
  left (`transitionSelection.js`, rule 1); `readTrigger` passes it on, clash detection keeps
  leaving and entering animations apart, and the Animation tab's Trigger choice is State, Leaving
  or Value for a transition.
- **A Knob has no Background or Text section** of its own (its words are its Labels parts), yet the
  old list offered "the control itself › Text colour" for it. The path bar offers a section only
  where the control has one.

Not built in this step: picking on a stage by click, double-click and Ctrl+click belongs to the
Designer's stage (step 5); the dock tab has the path bar and Browse.

Verified locally: `npm run test:all`, `npm run build`, svelte-check (one warning, there before),
`npm run lint`, the Animation tab and panel-motion browser checks (the second drives a real click,
long press, flick and wheel at a button in the Preview), the C++ tests with scripting on, and
`PanelValueModelTests` with the short-path cases the web test has. Not run: the app under Xvfb,
and Windows, whose compiler is CI's to give.

## As built: step 2 (2026-11-24)

The Text engine, verified as the last paragraph says.

- **A fourth kind, `text`** (`utils/textEffects.js`), beside transition, keyframes and sequence. An
  effect is `effect` (typewriter, explode, roll, push, wipe, crossfade, shimmer), `way` (in or
  out), `split` (letter, word, line or whole), `order` (forward, backward, from centre, random),
  `stagger` in ms between pieces, `duration` per piece, and only where the effect has one a
  `direction` (roll, push, wipe), `scatter` and `scale` (explode) or a `colour` (typewriter's
  arrival colour, shimmer's light). It plays on the control's own words (`Text`) or a part's
  (`Parts.<name>`). Its triggers are a keyframe animation's — always, state, value, beat, script,
  event — and one of its own, `textChange`: when the words change, or only when they change to
  the value or to the name.
- **Pieces, not characters.** Words are cut by grapheme (`Intl.Segmenter`), so an accented letter
  or an emoji is one piece; in scripts whose letters join (Arabic, Devanagari and the rest named
  in `JOINING`) a letter split falls back to words, since a letter cut out of its word changes
  shape. Each piece is an inline span with its own CSS animation and a delay from its rank; the
  keyframes are generated per effect, named `ce-tx-<hash>-…`, and an in effect fills backwards so
  nothing shows before its turn. Random order is seeded from the words, so it is the same every
  time those words play.
- **Where it draws.** A control's HTML text, line by line, and a custom component part's text
  (`InteractivePartRenderer`). Text the canvas draws as SVG — an outline, a glow, a gradient
  fill, text on a curve — plays the effect on the whole text block instead; the hint in the tab
  says so. The text box clips what an effect moves out of it (`overflow: hidden` on the content),
  which is the label clipping the plan asked for.
- **The player** draws with the same `PanelPreviewSurface`, so effects play in the plug-in as in
  the Preview. A Label with animations is not folded into static scenery (`staticPartBaking.js`
  already refused anything with an Animations section).
- **`ce.anim.play(control, name)`** plays a text effect as it plays a keyframe animation; its
  refusal names both ("The animations it can play: …"), and the Values tab's check agrees. The
  manual, help bundle and API explorer are regenerated; the seven preludes did not change, since
  the call did not.
- **The Animation tab**: Text is a fourth Kind. Its pane (`components/animation/TextEffectEditor`)
  has Effect with In/Out, Cut into, Order and ms apart, then what the effect has — Moves, Flies,
  Arrives in or Light — and Plays on, the path bar narrowed to the words and the parts with text.
  The duration reads "Each piece". The trigger list adds "Words change", with Waits for: any
  words, the value, the name.

**The name ↔ value swap is built on the words, not on the Dragging state**, which is a change from
the plan above, for a reason found in step 1: a knob draws no words. Its name and value are Labels
attached to it, and a Label has no Dragging state — the knob has. So:

- a Label gets a new `Text.shows` mode, `nameValue` ("Name, value while touched, of"): it shows its
  source's name, and its value while the source is pressed or dragged. The surface writes which
  one it is showing to `Text.shownAs` (`labelText.js` `shownAs`);
- the recipe (`nameValueSwapPatch`, the "Name ↔ value" button in the Presets strip) writes four
  effects onto that Label, each waiting for its words: on a press the value pushes in from the
  left as the name is pushed out to the right, and on release the value crossfades out while the
  name types back in, 150 ms later, each letter arriving pale pink and settling to the Label's
  colour. Every one of them is an ordinary text effect, editable in the tab afterwards;
- an out effect needs the words that are leaving, which are already gone from the model. The
  canvas keeps a snapshot of the old words and their styles — a ghost — plays the out effect on
  it over the new words, and drops it when the effect has run. Per-line styles on the ghost are
  approximate, which is visible only when the two sets of words are styled differently;
- the button works on the Label itself, or on the armed control's attached Label showing
  `nameValue` or its name; with neither it says what to make first, and writes nothing.

**Found on the way, and fixed: a Label could not be given an animation at all.** A Label has no
Animations section, and a write to `Animations.<name>` on a control without one was dropped without
a word — the tab's Add, the States tab's Motion slots and the recipe all silently did nothing on a
Label. `animationModel.js` `animationsPatch` writes the whole section from its defaults when it is
missing, and all three use it.

Not built: hover peeks (an effect shown while the pointer is over its row), text drawn by a
slider's handle label or a control's own anatomy (a knob's tick labels; built since, below), and
shimmer as anything but a sweep, once or looped. Saving an effect as a preset is step 4.

Verified locally: `npm run test:all`, `npm run build`, svelte-check (the one warning from before),
`npm run lint`, and the Animation tab and panel-motion browser checks. The second plays a
typewriter from a script on a Label in the Preview and counts its animated letters, then presses
and releases a knob whose name Label carries the swap, and checks the value pushing in over the
name's ghost and the name typing back. Not run: the app under Xvfb, so WebKitGTK has not drawn an
effect yet (see Open), and Windows.

## As built: step 3 (2026-11-24)

Pattern and Paint, and the loop budget's measurement.

**Paint: a gradient that eases** (`utils/gradientPaint.js`). A fill gradient was one `background:
linear-gradient(…)`, which CSS cannot blend, so a state that turned it swapped the picture at the
end. It is now written with its angle, centre and stops in custom properties registered with a type
(`<angle>`, `<color>`, `<percentage>`, not inherited), which interpolate: a transition on the colour
timing glides the angle, the centre and every stop's colour and place. The stop list is padded with
copies of its last stop to 4, 8 or 12, so two states of one gradient share their declaration and only
the properties move. What still jumps: a change of type, a mesh or square ramp, more than twelve
stops (with edge hardness, which triples them, five stops is already thirteen). All three painters
write it — the background's gradient layer, a fill absorbed onto the control or a part, a round
shape's gradient layer — through `gradientBackgroundCSS`, which falls back to `gradientToCSS`.

- **A loop.** Keyframe frames gained `turn` (degrees added to the angle) and `shift` (percent added
  to every stop), played on a fifth channel, `gradient`, beside paint, shape, stroke and text, and
  carried as `--ce-kf-gradient` to the layer that paints the gradient. The frames editor shows them
  where the control's fill has a gradient. The **Gradient sheen** preset is the one-click use.
- **A target.** "Background › Gradient" for transitions, on the colour timing; the tab's note now
  says a gradient glides. Not offered to a sequence, which moves numbers and colours along a track:
  it says so if one is given.
- **The same picture.** The visual golden's summary puts the properties back before it compares,
  and the GAIA fader's gradient came out byte-identical: the eased form draws what the old one drew.
  `gradientPaint.test.js` holds every type to `gradientToCSS` the same way.

**Pattern: one tile, tinted, tiled, moving** (`utils/patternLayers.js`, `PatternLayers.svelte`,
`sections/PatternsEditor.svelte`). `Background.Patterns` holds any number, each a tile (ten built in:
four waveforms, dots, stripes, grid, checks, chevrons, scan lines; or an image read into the panel
as a data URL — never a path, which would not reach the plug-in), a tint, opacity, size, repeat
(everywhere, a row, a column), placement, offset, blend, flips, and **behind** the content or **in
front** of it. The owner's "Wave" is a sine row behind the word and dots in front of it.

- **Tinted** by being a mask: the element is filled with the tint and shows only where the tile is
  opaque, which is "a single-colour image, tinted on the fly". The tint is `background-color` on the
  colour timing, so it is a target too: "Background › Pattern 1 tint".
- **Moving** without repainting: a mover one tile in size slides by its own width and starts again,
  carrying a painted area a tile larger than the control on every side. A translate is composited;
  a diagonal is two movers, each looping on its own axis. A row moves only along itself, a column
  only down itself, and the editor says so when the direction would hold it still.
- **Where it moves**: in Preview, on the Animation tab's stage, in the player. On the design canvas
  it is drawn still (the owner's rule: the canvas never moves on its own), and under reduced motion,
  the operating system's or the Preview's own.
- **Never folded into a still.** A Label is scenery and scenery is a still picture; a Label with a
  pattern is kept live (`sceneryModel.js`), and a custom component's part with one is never baked
  (`staticPartBaking.js`).
- Saved whole, as Animations are: the type's defaults have no Patterns, so nothing else in a saved
  panel changed.

**WebKitGTK, checked.** A probe of each feature, read mid-animation rather than asked of
`CSS.supports`, in WebKitGTK 2.52.6 (Ubuntu 24.04's) and Chromium 158: registered properties
interpolate inside a gradient and in keyframes, `clip-path: inset()` and the `translate` property
animate, `mask-image` works both prefixed and not, `steps(n, jump-end)` is understood. Then the
panel-motion fixture itself in WebKitGTK, the real components: the chrome button's gradient was at
168.84° and a stop half-way to red mid-hover, then 270° and red; the conic gradient's turn moved; the
Wave's sine drew behind the word and the dots in front, both movers advancing. Where registration is
missing (WebKitGTK before 2.40) the same CSS draws the same gradient and jumps, as before.

**The loop budget, measured** (`tools/scripts/measure-loop-budget.mjs`). Pages of 200 × 60 labels,
each with one loop, written by the renderers' own functions; CPU of the browser's whole process tree
as a percentage of one core, 8 s a sample, on a 4-thread container with no GPU — both engines draw in
software here, which makes compositing dearer than on a desktop with a GPU, so read the numbers as an
upper bound and the ratios as what carries over. Idle: Chromium 4.9 %, WebKitGTK 3.5 %.

| Loops on a panel | 1 | 5 | 10 | 25 | 50 |
|---|---|---|---|---|---|
| Chromium, a moving pattern | 10.7 | 13.1 | 17.5 | 27.6 | 45.6 |
| Chromium, the same at 30 fps | 8.1 | 10.2 | 12.1 | 19.1 | 29.3 |
| Chromium, a diagonal (two movers) | 10.7 | 14.6 | 18.5 | 32.1 | 53.7 |
| Chromium, a turning gradient | 14.2 | 21.4 | 27.2 | 51.1 | 87.1 |
| Chromium, mask-position (not taken) | 13.9 | 22.7 | 29.4 | 47.5 | 82.8 |
| WebKitGTK, a moving pattern | 15.9 | 22.7 | 33.2 | 64.3 | 100.9 |
| WebKitGTK, the same at 30 fps | 10.7 | 14.5 | 19.5 | 34.5 | 58.5 |
| WebKitGTK, a turning gradient | 15.5 | 22.4 | 32.4 | 58.9 | 100.8 |

What it says. A still pattern costs nothing measurable, even fifty. The first moving loop costs the
most — it keeps the window drawing sixty frames a second: +6 % of a core in Chromium, +12 % in
WebKitGTK here — and each one after it about 0.7 % (Chromium) and 1.7 % (WebKitGTK). A 30 fps cap
saves about 40 % in both. In Chromium, moving by translate costs half what moving the mask does, which
is the reason for the movers; in software WebKitGTK they cost the same. A turning gradient is
repainted every frame and costs about twice a pattern. Frame rate held at 60 up to 25 loops in both,
and fell to 56 at 50 in WebKitGTK. And the rule the design began with holds: ten plug-in windows
each with one loop pay the first loop's cost ten times (60 % and 120 % of a core here), where one
window with ten pays it once.

**The number, for the owner to decide**: ten moving loops a panel, a turning gradient counting as
two. Under it the cost here is at most +13 % of a core in Chromium and +30 % in software WebKitGTK;
over it the editor would say so, not refuse. With it, two choices: whether the exported plug-in caps
loops at 30 frames a second (−40 %; the cap is built, `fps` on `PatternLayers`, and not switched on),
and whether the warning counts windows as well as loops. Nothing enforces a number until the owner
picks one.

Found on the way, and fixed:

- **The type check had stopped checking.** svelte-check, like TypeScript's editor service, disables a
  project whose `.js` and `.svelte` files pass 20 MB, then reports success on the few files it
  opened. This project was within a few hundred kilobytes of the line, and this step's code crossed it:
  "1921 FILES 0 ERRORS" became "73 FILES 0 ERRORS". `jsconfig.json` now sets `disableSizeLimit`, a
  test holds it there, and the first full run found a real slip in this step's own Patterns section.
- **A part's absorbed fill** spread a colour list that some callers leave unset; the panel-motion
  fixture failed to mount at all until it did not. An absorbed fill now plays the one channel its
  fill needs: a colour's, or a gradient's.

Not built: image fills that animate (Paint's last item), a pattern's opacity, size or speed easing
between states (they switch; its tint fades), patterns in front of a part's content (behind works,
through BackgroundRenderer), and `ce.anim.pattern` (step 5). A script can already set any pattern
field by path: `set("Wave.Background.Patterns.pattern1.tint", "FFFF0000")`.

Verified locally: `npm run test:all`, `npm run build`, `npm run lint`, svelte-check over the whole
project (1,925 files; the one warning from before), the Animation tab and panel-motion browser checks
in Chromium, the panel-motion fixture's Pattern and Paint controls in WebKitGTK, and the loop budget
in both. No C++ changed. Not run: Windows, and WebView2 itself — Chromium is its engine, not it.

## As built: step 4 (2026-11-24)

Animation presets of your own: saved, kept, applied linked, carried, shared as files.

- **The model** (`utils/animationPresetModel.js`). A preset is data, so it carries what its
  animations depend on: the animations themselves (as the control stores them, without the link),
  the state changes they ease — only those: a hover lift takes the Hover state's scale, not the fill
  colour Hover also sets — and the settings a recipe needs (the name ↔ value swap's
  `Text.shows`). Targets were already relative to the control, so "Cutoff › Labels › Title" is
  "the control's title label" with nothing to translate; `presetNeeds` names the states, parts and
  sections a control must have, and the save form says before saving which kinds of control those
  are. Two sizes: an **effect** (one animation) and a **recipe** (all of a control's). A **scene**
  waits for panel scenes, in step 5. **Colours**: keep them, or leave colour to the control, which
  carries no colour at all — no frame colour, no colour a state sets.
- **Linked, as a control set is, and as text styles are.** Applied linked, each animation is written
  whole, so the player and an export need nothing new, with `preset: { id, revision, from }`. An
  override is a setting that differs from the version it follows, worked out, not stored — the text
  styles' way rather than the control set's pins. A new version reaches every follower but what
  each overrode. Revert, Clear overrides, Detach and Apply to preset are each one undo step, which
  puts every follower and the panel's copy back together.
- **Where they live** (`stores/animationPresetLibrary.js`). Built-in: the code presets, applied as
  before. Mine: this machine's storage (localStorage, as control sets, card presets and saved scripts
  are; app settings drop keys they do not know). This panel: `animationPresets` at the document's
  root, written as soon as a preset is used there, because the panel's copy is what its linked
  animations follow — which is also how it reaches another machine and the plug-in, and why taking a
  preset out of your library leaves every panel its copy. Saved on the "right or absent" rule, each
  entry checked as it is read; declared in the document schema, the validator regenerated.
- **Shared as a file.** `.ceanim`, JSON, through the typed-document bridge the CTRL49 screen uses —
  one C++ line, the kind in `typedDocumentKind` — and in a plain browser a download and a file input.
  A file from a newer CEditor, or one with a kind this one cannot play, is refused with the reason.
  The same preset in the same or a newer version is not imported twice.
- **Offered, not taken.** No other carried thing (fonts, icons, card presets, control sets) offers
  itself to your library; the `adopt` functions that exist have no callers. A panel carrying presets
  you lack says so in the library, with **Add to my library**. Your library's newer version of a
  preset the panel carries is offered on the card ("Bring it in") and in the library ("Update
  panel"), never applied by itself.
- **The tab.** **Save as preset…** beside Debug; the card above Kind on a linked animation, its
  overrides marked as the properties panel marks a control set's (the bar, the bold name), each with
  Revert; **Library…** at the end of the presets, an overlay of Mine and This panel. And a Label,
  which starts with no Animations section, now gets **Give it animations** where the tab used to say
  only that it had none — steps 2 and 4 both put animations on Labels.

Found on the way, and fixed: **preparing an export broke under plain Node.** The saved document
reads every preset a panel carries, and the first version did it by importing the preset model —
which brings the interaction runtime, which has an import only the bundler resolves. The Windows
export job runs `prepare-export-panel.mjs` under plain Node, and it stopped at that import; the suite
caught it (`exportToolsPlainNode.test.js`). The format — reading, checking, writing a preset — is now
`utils/animationPresetFormat.js`, which imports nothing, with its two copied facts (the animation
kinds, the rule for a name) held to the model's by a test.

Not built: previews recorded from the stage on each card (the library shows name, category, size and
version; built since as stand-ins, "As built: previews on the library cards", below), scene presets
(step 5), and an offer at the moment a panel opens rather than in the library. Built-in presets are not linkable; save the applied result as your own to link it.

Verified locally: `npm run test:all`, `npm run build`, `npm run lint`, svelte-check over the whole
project, the browser checks (the Animation tab check now saves a preset from the tab, overrides and
reverts a setting, applies a linked copy from the library, exports a real `.ceanim` download and
imports one through the file picker, and adopts a preset a panel carried), and the one C++ change
compiled with GCC (`-fsyntax-only`, as `CLAUDE.md` gives it). Not run: MSVC, and the app's own file
dialogs, which are the CTRL49 screen's already.

## As built: the loop budget (2026-11-24)

The owner's answer to step 3's measurement: ten, a warning and not a refusal, and asked how it is
given. Not a popup — that interrupts and is clicked away — but the three places CEditor already
says such things, each in its own words, each a click away from the loops themselves:

- **The status bar** (`layout/StatusBar.svelte`): `4 loops` while the panel has any, amber and
  `12 loops · 10 is the budget` above it, as the MIDI item turns amber when its port cannot send.
- **The Animation tab's chips**: `Panel: 12 loops`, beside "2 targets do nothing" and "1 clash".
- **The Export tab**, which Export Plugin opens: a section, Animation, whose note says the count —
  and above ten that each open plug-in window uses more processor time than ten would, and that the
  plug-in still builds.

Each one's tooltip lists the loops ("Wave › Pattern 1", "Chrome › sheen (counts 2)") and each click
selects the next looping control with the Animation tab open on it (`stores/loopBudgetStore.js`).
What counts is `utils/loopBudget.js`: a moving pattern, a looping keyframe animation (a gradient
loop counts two), a looping text effect or sequence; a loop that plays while a state holds counts,
since it is what the panel can be doing.

The owner's second question — count the plug-in windows? — has no number to count: the editor
cannot know how many windows someone opens, so the Export note says each open window pays it again.

**Patterns at 30 fps**, the Export tab's switch (`exportSettings.patternFps`): off by default. The
player reads it as it loads the panel (`stores/patternFrameCap.js`) and moving patterns step thirty
times a second, about 40 % less processor time in both engines; keyframe animations keep their
easing, which steps would break. The editor's Preview always moves them every frame.

## As built: step 5a (2026-11-24)

The Animation Designer, the document tab of its own. Step 5 is three: **5a** the Designer, where a
scene is made and posed under the playhead; **5b** panel scenes playing on their triggers in
Preview and the plug-in; **5c** the scripting calls and the gesture clocks.

- **A tab, one per panel** (`stores/panels.js`: `openAnimationDesigner`, `closeAnimationDesigner`).
  It is reached from File › Animation Designer, from the tab strip's **+** tray, and from the
  maximize button at the top of the dock's Animation tab. It shows as "Animation · Wave Demo", owns
  the window's chrome as the device profile designer does (`utils/workspaceChrome.js`), and closes
  with its panel. In front, it is **not the active panel**: `resolvePanelSelection` gives none, so
  paste, insert and Delete never reach a panel nobody can see, and every write goes by the panel's
  id (`updatePanel`, `applyControlPatchesById`). Save, with it in front, saves that panel.
- **The model** (`utils/sceneModel.js`). A scene is a name, a trigger (panel opens, a state, an
  event, the beat, a script — stored now, played in 5b), a length, a loop flag and clips; a clip is
  one effect on one place of one control (the whole control, its text, or a part) with a start and
  a length. The checking and the reading are `utils/sceneFormat.js`, which imports nothing, for the
  reason step 4 found: the saved document is read under plain Node by the Windows export job.
- **One animation, two views, never a copy.** The scenes list shows the panel's scenes and, under
  them, **Controls' own**: every control's existing keyframe and text animations, each as a scene of
  one clip (`controlScenes`). Moving or stretching that clip writes the animation's own delay and
  duration, its settings write the animation; it takes no new clips, and says so.
- **The library** is the built-in effects by category — Text, Swap, Move, Paint — and **Mine**, your
  presets. Drag a card onto a control on the stage or onto a track; click it to put it on the picked
  control. A text effect on a control with no text of its own is refused with the reason.
- **The stage** is the panel's own preview surface, with Preview mode off, so nothing on it turns,
  presses or sends; a layer above it picks controls and takes drops. **Try a trigger** holds Hover or
  Press for a moment, which is how a control's state animations are seen without Preview.
- **The timeline** (`SceneTimeline.svelte`): a ruler that scrubs, a track per place, clips that drag,
  copy with Alt, stretch by the grip, nudge with the arrows and go with Delete, all snapped (10, 50 or
  100 ms). A scene is never shorter than its clips.
- **Clip settings** (`ClipSettings.svelte`): where it plays, start, length, each piece's length for
  text, easing, and the effect itself in the same text effect editor and frames editor the dock tab
  uses. **Save as preset** keeps the clip's effect in your library (`saveEffectAsPreset`), unlinked.
- **Playing, which is only ever the playhead.** As the owner decided, the stage plays a scene by
  posing it: the playhead's time is handed to every control through a context (`stores/sceneStage.js`),
  and each clip becomes the same CSS keyframes the controls already play, held at that moment —
  `animation-delay` set back by the time and `paused`, so the browser draws the exact frame with no
  per-frame script (`timing(…, { at })` in `keyframeAnimation.js`, `textPieceStyles(…, { at })`). Play
  moves the playhead at ¼, ½ or full speed. A control a scene moves is never folded into the panel's
  still scenery, as a control a script touches is not.
- **Undo is the Designer's own** (`registerHistoryContext`, kind `animationDesigner`), over the scenes
  and the animations of the controls that have any — not the panel's whole history.

**Why `animationScenes` and not `scenes`.** HoSTage, the instrument host, already has scenes: a
snapshot of its parts. A panel key named `scenes` would read as one of those to anyone who met it in
a file, and would collide the day a panel carries host state. Saved on the "right or absent" rule:
a scene that does not read as one is not written, and a panel with none writes no key. Declared in
the document schema, the validator regenerated.

Not built in 5a: playing on a trigger outside the Designer (5b), the gesture clocks and
`ce.anim.play` (5c), pattern and value-drawn clips (a pattern's scroll is still set on its layer),
and scene presets.

Verified locally: `npm run test:all`, `npm run build`, `npm run lint`, svelte-check over the whole
project, and the browser checks, among them a new one, `animationDesigner` (12 checks): it makes a
scene, picks a control on the stage and puts an effect on it, has a text effect on a knob refused,
scrubs and finds the stage posed (paused, the delay moved back), drags a clip on the grid, undoes,
copies with Alt, plays, retimes a control's own animation in place, and finds the scene in the saved
document. The tab itself — opening, naming, closing with its panel, never the active panel — is held
by `test/animationDesignerTab.test.js`. The same page in WebKitGTK 2.52 under Xvfb: the stage posed
as in Chromium (the knob's fade paused 0.24 s in, each letter held the same way). No C++ changed.
Not run: the Designer inside the real app, which waits for 5b, when there is something on a trigger
to see.

Found there, and left for a change of its own: in WebKitGTK the default knob draws as squares — the
cap a square, the value arc a box. Its fills are HTML in an SVG `<foreignObject>` cut by an SVG
`<mask>` (`editor/SliderShapeFill.svelte`), and WebKit does not apply a mask to a foreignObject. It is
so before any scene touches the knob, and Chromium, so Windows, is unaffected; the Linux app and the
Linux plug-ins are not. Fixed in the two commits after this one: the fill is drawn with no layer of its
own and cut by an SVG clip (`utils/shapeClip.js`, `editor/SliderShapeFill.svelte`), and `CLAUDE.md`
now has the rules WebKit taught; a plate's material and shadows became SVG filters on groups round
it, so all 1,515 slider fills of the 79 built-in sets draw in order. A third commit drew what a set
gave a shadow — LCDs, group frames, the Macro, XY pads, dropdowns, blank on Linux until the shadow
filter's region was given in fractions of its box — and every one of the 79 sets now draws in
WebKitGTK as in Chromium.

## As built: step 5b (2026-11-24)

Panel scenes play by themselves where the panel is live: the editor's Preview and the exported
plug-in, which are the same surface (`PanelPreviewSurface`, which `Player.svelte` mounts).

- **The runtime** (`utils/sceneRuntime.js`) says which scenes run and in which phase; each clip is
  the CSS animation its control already plays (`sceneControlOutput`, step 5a). Starting a scene flips
  its phase, which restarts all its animations. The surface owns one (`createSceneRunStore`,
  `stores/sceneStage.js`) and hands it to its controls as the context the Designer's stage uses, now
  holding a list of plays; every control draws each scene running on it.
- **Triggers.**
  - **Panel opens:** when the surface first shows a panel, and when it shows another. Preview mounts
    the surface each time it starts, so starting Preview plays the opening again.
  - **A control enters a state:** reported by the control itself, but only when some scene waits on
    it (`listeners.state`). It fires on each state that starts to hold, and `default` when the last
    one stops ("Back to Base"). Not on the first look, as the keyframe player does not.
  - **A gesture:** the Events row's recogniser (`utils/gestureEvents.js`) tells the surface through a
    new `onGesture` (click, flick, and a long press at the usual hold), and the surface reports the
    double-click and the wheel itself.
  - **The beat:** every so many beats while the transport runs, heard only when some scene waits on
    it. Not on the first look, so a transport already running does not set off every beat scene.
  - **A script:** waits for step 5c; the runtime's `start(idOrName)` is there for it.
- **The defaults put to the owner with step 5b's questions**, to be changed in `sceneRuntime.js` if
  the answers differ:
  - a scene that ends holds its last frame, posed and paused, so nothing keeps running;
  - a trigger that comes again restarts it from the top;
  - a loop starts again each time its length has passed;
  - with reduced motion, a scene goes straight to its last frame;
  - entering Preview plays the opening.
- **Not inside the Designer.** Its stage is a live surface too. A surface inside another's stage makes
  no runtime of its own, so there a scene still moves only under the playhead.
- **The Designer** now says what a scene waits for. A state scene picks its control and the state
  (the control's own list, from `buildStateTargetOptions`, plus Back to Base). An event scene picks
  its gesture, and a beat scene how many beats. Each scene's row names its trigger in words: "Cutoff
  enters Hover", "Click on Start", "Every 4 beats".
- **The loop budget** counts a looping scene's clips, 1 each and 2 for one that turns a gradient, as
  the controls' own loops are counted. Its click-through opens the Designer for a scene's loop.
- **Into the plug-in.** The export payload is the editor's own serialised panel, so it carries
  `animationScenes`. The C++ player hands the panel to the page as the JSON text it is, and the page
  reads it with `deserializePanel`. `test/sceneExport.test.js` holds both ends.

Verified locally: `npm run test:all`, `npm run build`, `npm run lint`, svelte-check, and the browser
checks, among them a new one, `scenePlayback`, run in Chromium and in WebKitGTK 2.52. It checks
that the opening scene runs by itself and then holds its end, posed; that a click and a hover start
their scenes, and a second click restarts one; that a loop restarts; that the Designer's stage stays
still; and that reduced motion goes straight to the end. `test/sceneRuntime.test.js` holds the
runtime's timing on a fake clock. No C++ changed.

## As built: step 5c, the script calls (2026-11-25)

Scripts reach the scenes, as the Scripting section proposed. Every call is drawn, not computed, so
it works only while the panel's window is open (`runtime: 'webview'`). The C++ preludes carry stubs
for them, regenerated by `gen-script-modules.mjs`. With no window, a call returns false and nothing
waits.

- **`ce.anim.play(scene [, opts])`.** One name is a panel scene, whatever its trigger.
  `opts.done(completed)` is true at the end, and false when the run is cut short by another start,
  a seek, or the scene going. The two-name form is unchanged, and a control's name alone still says
  that it wants an animation's name too.
- **`ce.anim.seek(scene, position)`.** Holds a scene, paused, at 0 to 1 of its length, so a script
  can be the scene's clock.
- **`ce.anim.effect(target, effect [, opts])`.** Plays a library effect, or one of the panel's
  presets, by name on a control, its `.Text` or a part. There is at most one such effect per place,
  so a new one replaces the last, and it holds its last frame. "Mine" presets are left out on
  purpose: they live on one machine, and a script naming one would fail in the plug-in.
- **`ce.anim.swap(target, text [, effect [, opts]])`.** The old words play the effect's "out"; then
  the new text is written and plays its "in". Cut short, it writes nothing and reports done(false).
- **`ce.anim.pattern(target, opts)`.** A pattern's tint, opacity, speed or direction, written as
  `set()` would write it.
- **How a script finds the surface.** The runtime gained done callbacks, `seek` and one-off effects
  (`utils/sceneRuntime.js`). A registry keyed by panel id (`registerSceneRun` in
  `stores/sceneStage.js`) lets a script, which knows its panel and not the surface, reach the live
  surface drawing it. The resolving of effects, targets and swaps is in `utils/sceneScript.js`.
- **The bundle.** `main` had crept back to its size limit (4,001 kB of 4,000), which exists to catch
  that. Two things every start parsed and few sessions use now load when asked: the Ctrlr panel
  importer, and the custom-component stress panel. `main` is 3,795 kB.

Verified locally:
- the full node suite, with the API's own checks passing: examples, the refusal table, the cost
  table, the scripting manual and the member count;
- `test/sceneScripts.test.js` and `test/sceneRuntime.test.js`;
- the browser checks this touches — `scenePlayback`, now including a script that plays, seeks,
  places an effect and swaps words; `animationDesigner`; `valuesSidebar`; and
  `behaviourCustomStress`, which opens the now-lazy stress panel.

Not run: the C++ engines with their regenerated stub lists (CI's Windows job compiles them).

## As built: step 5c, gestures that drive a scene (2026-11-25)

A scene's playhead can be a hand on a control instead of time, as "Gestures that drive a scene"
above planned.

- **The clock.** A scene has an optional `clock` (`cleanClock` in `utils/sceneFormat.js`):
  - `source`: `value`, `drag`, `wheel`, `pointerX` or `pointerY`. Time is stored as no clock;
  - `controlId`: the control it listens to;
  - `span`: pixels for the whole scene for a drag (130 by default), notches for the wheel (10);
  - `direction`: up, down, left or right, for a drag;
  - `follow`: exact, smooth, spring or fluid;
  - `release`: what a drag does when let go (stay, back or carry on), and what the pointer clocks
    do when the pointer leaves (stay or back).
- **The maths** is `utils/sceneClock.js`, pure. An input sets where the scene should be, 0 to 1;
  each frame moves what is shown towards it. Smooth closes about 63 % of the gap in 90 ms. The
  spring is damped a little under critical, so it overshoots by about 1 % and settles. A drag let go
  with **carry** keeps its speed, which falls to about 37 % in 300 ms. Fluid is critically damped
  (it never passes the target) and carries for 900 ms; see "As built: Fluidly", below.
- **The runtime** (`utils/sceneRuntime.js`) takes `input(controlId, kind, payload)`. A driven scene
  is always on show, posed at its clock's position. It is held at its start until the hand first
  moves it, and its value clock starts where the value already is. It never answers a trigger,
  `start` or a loop. It runs a frame loop only while some clock is still catching up, and stops
  when they have all settled. `seek` from a script puts a driven scene where it says, until the
  hand moves it again.
- **The inputs:**
  - a control reports its value when a scene listens to it (`CanvasControl.svelte`);
  - the preview reports the pointer over a control and its leaving, and wheel notches;
  - `watchGesture` gained `onDrag`: press, drag offsets in the panel's pixels, and the release
    speed. The press tracker's result now carries `vx` and `vy`.

  Each input is sent only for a control some scene listens to.
- **Shared, never taken.** Dragging a knob still turns it, and the scene on that drag follows
  along. The Designer says so when a drag or the wheel is picked on a control with a value.
- **Reduced motion.** A driven scene still follows the hand, since it is the hand, but exactly,
  and a drag let go does not carry on.
- **The Designer.** It has a **Driven by** select, with time first. Choosing a control replaces the
  trigger fields with the control, the span and direction, **Follows**, and what happens when let
  go. **Loop** is hidden for a driven scene, and the loop budget does not count one, since it moves
  only while the hand does.

Left out, for now:
- **A gesture heard on one part** rather than the whole control. The path bar already picks parts
  for clips; a clock on a part needs the part's own hit area, which the preview does not report.
- **The wheel switch** the plan mentions. The one controls have, `Behavior.wheelEnabled` on a
  range control, decides whether the wheel changes its value, and still does. A scene driven by the
  wheel on a control is an opt-in of its own: it hears the wheel on any control that is not
  read-only, and takes it there, so the page does not scroll under it.

Verified locally:
- `test/sceneClock.test.js` (new): the format, drag, release, follow and the runtime with frames
  that come only when told;
- `test/gestureEvents.test.js`, `test/loopBudget.test.js`, `test/sceneRuntime.test.js`,
  `test/sceneModel.test.js`;
- the browser checks `scenePlayback`, now with a drag that moves a scene 400 ms of 1,000 for 40 px of
  100 and keeps it there when let go, and a knob whose value moves another; and
  `animationDesigner`, which drives a scene by a drag and sets it back to time;
- the same drag in WebKitGTK 2.52 under Xvfb, posed exactly as in Chromium.

## As built: step 6, value-drawn, knobs first (2026-11-25)

The fifth engine: an effect that moves what a knob's value draws (its arc, its ring, its pointer)
for a moment, then hands back to the value.

- **Where it enters.** Every knob is drawn from the same value signals: the default knob and the
  control sets' knobs by `SliderFamilyRenderer`, which already chose the drawn value in one place
  (`glide ?? targetValues`, for the value glide), and the knob forms by `ControlAnatomy` (`p`, which
  the illustrated forms take too). Both now take a `drawnValue`, and `CanvasControl` works it out.
  Not "42 renderers five ways" for knobs, then: two, reading one number. Linear sliders draw
  through the same renderer, so they get it too.
- **The clip.** A new place, `Value` ("what the value draws"), and a new kind, `value`, which go
  together and only together (`cleanClip`). Frames are `{ at, value }` (a point of the range),
  `{ at, by }` (so far from the live value) or `{ at }` (the live value), eased per stretch as a
  keyframe animation is.
- **The engine** is `utils/valueDrawn.js`, pure. Drawn values are SVG attributes CSS cannot animate,
  so it is worked out a frame at a time, as the value glide already was. A running play's clock
  starts when the control first sees it, as its CSS animations do, and starts again when the play
  is restarted (its phase flips). Posed plays — the Designer's playhead, a seek, a scene a hand
  drives — give their moment themselves. The frame loop runs only while a value clip is ahead.
- **The promises.** It moves the drawing, never the value: nothing is sent, the readout says what
  the value is. A clip hands back when it ends, whatever the scene's last frame (a finished scene
  holds its last frame; a value clip's last frame is the value). Before it starts, it holds its first
  frame, as every clip does. While the control is dragged, the hand wins. With reduced motion a scene
  goes to its end, which is the value.
- **The library**, a **Value** category: Ring sweep, Rise to value, Fall to value, Reach full and
  back, and Wiggle. Each ends on the live value, which a test holds for every one.
- **The Designer.** A value effect goes on the control's Value track. It is refused, with the
  reason, on a control that draws no value (a range slider's two handles included). Its settings
  have a frame editor of their own (`ValueFramesEditor.svelte`), which warns when the last frame is
  not the value.
- **Scripts.** `ce.anim.effect("Cutoff", "Ring sweep")`: the control alone, or `Cutoff.Value`, is
  what its value draws. A value effect anywhere else, or another effect on `.Value`, is refused with
  the reason.
- **The loop budget** counts a looping value clip as two, since it is redrawn every frame, as a
  moving gradient is repainted. That is reasoning, not a measurement.

Left out, for now (the first two are built since: see "As built: value effects, finished"):
- **Saving a value clip as a preset.** Presets hold a control's own animations, and a value effect
  is not one of those yet; the button is hidden on a value clip rather than saving something that
  would not apply.
- **A control's own value animations** (the Animation tab's rows, on Hover or a click). A scene
  with a state or gesture trigger on the knob does the same today.
- **The other families:** the Macro's ring, meters, XY pads, envelopes, and custom components that
  carry knobs. Each draws its value its own way.
- **Scene presets**, such as a ring sweep over every knob 0.15 s apart.

Verified locally:
- `test/valueDrawn.test.js` (new): the format, frames, the sweep's shape, every library effect ending
  on the value, plays posed and running, the hand winning, which controls draw a value, and the loop
  budget; `test/sceneScripts.test.js` for the script call;
- the browser checks `scenePlayback`, where a script's ring sweep takes a knob drawn from parts, one
  drawn as a form and a linear slider from nothing to full and back to exactly the value, their
  handles moving with it, a seek holds it at full, and with reduced motion it goes straight to the
  value; and `animationDesigner`, where a ring sweep placed on a knob poses the stage where the
  engine says, and is refused on a Label;
- the checks over what the change touched: `anatomyForms`, `macroSetKnob`, `shapeClip`, `panelMotion`,
  `animationTab` and `playerInbound`, and the component harness's knob and slider cases;
- the same sweep in WebKitGTK 2.52 under Xvfb: 0.5, 0.999 at the peak, 0.5 after, for both knobs.

## As built: value effects, finished (2026-11-25)

The first of the things step 6 left out, taken up one at a time at the owner's request.

- **A control's own value animations.** The Animation tab offers a fifth kind, **Value**, on a
  control that draws a value (`animationKindsFor`); on anything else it is not offered.
  - It plays on the triggers a keyframe animation does, except "all the time", which would never
    let the value be seen. Switching to it makes a ring sweep on the place `Value`.
  - Repeat is a count or a loop, so a wiggle can run while the knob is hovered.
  - Its frames use the Designer's value frame editor.
  - The runtime reads it into the control's keyframe catalogue (`readValueAnimation`), and the keyframe
    player plays it like any other entry. It reports each value animation playing with the moment its
    run began. `CanvasControl` turns those into plays of a one-clip scene (`ownValuePlay`) and draws
    them under any scene's value clips.
  - The engine gained repeats for this: a clip may run a number of times, or loop.
  - `ce.anim.play("Cutoff", "sweep")` plays one, as it plays a keyframe animation; the script
    console's value check knows it.
  - The Designer shows each one under **Controls' own**, on the knob's Value track.
- **Presets.** The preset format holds the value kind. A CEditor from before step 6 refuses such a
  file, as the format means it to.
  - A value preset fits only a control that draws a value, and says so on anything else.
  - The Designer's **Save as preset** works on a value clip (category Value), and **Mine** gives it
    back as a value effect.
- **The loop budget** counts a looping value animation as two, as it does a looping value clip.

Verified locally:
- `test/valueDrawn.test.js`: the kind offered and switched to, the player reporting a run and its
  start, a delay then a sweep then the hand-back, a loop's third run, the Designer's view, a preset
  fitting a knob and a slider and refusing a Label, and the loop weight;
- `test/animationPresetFormat.test.js`: the preset kinds are the model's, the value kind included;
- the browser checks `animationTab` (a knob is offered Value and a custom component is not; picking it
  makes a ring sweep with its three frames in the value editor) and `scenePlayback` (Cutoff's own
  wiggle loops while hovered, within its 6 %, and hands back exactly when the pointer leaves); and
  `panelMotion`, `animationDesigner` and `anatomyForms`, which exercise the keyframe player and the
  knob drawers.

## As built: scene presets (2026-11-25)

The third size of preset, the one step 4 and step 5a left out: a whole scene, kept to use again.
The record's example is "a ring sweep over any knobs, 0.15 s apart".

- **Slots, not controls.** A scene names its controls by id, and a preset is for any panel, so a
  preset names slots (`utils/scenePreset.js`). There is one slot per control the scene used, in the
  order they first play; the trigger's and the clock's control get slots too. Each slot keeps what
  the control was (its type and name, for choosing) and what its clips need of whichever control
  takes it: words for a text effect, a value for a value effect, the parts a clip plays on. A slot
  fits a control that has what it needs, whatever its type.
- **Two ways back onto a panel:**
  - **Mapped:** a control per slot. `defaultMapping` offers one of the same type first, in reading
    order, and never the same control twice.
  - **Repeated:** a preset of one slot, on every control that fits, left to right, each a gap after
    the last (150 ms unless changed). This is allowed only when nothing on a control starts or
    drives the preset: a hover on which knob would start them all?

  Either way the result is an ordinary new scene, which the panel carries, so a panel needs no copy
  of the preset.
- **The library** is `stores/scenePresetLibrary.js`: yours, in this machine's storage, as your
  animation presets are. Two are built in: **Knobs sweep in** (the ring sweep, repeated) and
  **Labels type in** (the typewriter, on everything with words of its own).
- **The Designer.** The scene row has **Save as preset**. The library has a **Scenes** category,
  whose cards open a small panel to map or repeat (`ScenePresetPanel.svelte`); one of yours can be
  removed there, and scenes already made from it stay.

Left out: scene presets in files and carried by a panel, as animation presets are (.ceanim, "This
panel"). A scene preset's place for that is the same typed-document route; nothing has needed it
yet. (Built since: "As built: scene presets as files and carried by a panel", below.)

Verified locally:
- `test/scenePreset.test.js` (new): slots and their needs, no control ids left in a preset, fitting by
  what a control has, a mapping same type first, a trigger following its slot, a refusal that names
  the control, a repeat left to right 150 ms apart, and a hover-started preset refusing to repeat;
- the browser check `animationDesigner`: the built-in **Knobs sweep in** makes a new scene on the
  panel's one knob, and a scene saved as a preset comes back as a new scene with its clips on the same
  controls, offered same type first.

## As built: value effects on the Macro and meters (2026-11-25)

Step 6 did knobs first, and sliders came with them. The two other families that draw a value of
their own now take the same effects:

- **The Macro.** It has no Behavior section; its position is `Macro.__value`, or `value`.
  `MacroRenderer` takes `drawnValue` for its ring, its pointer and its lanes' bars. A Macro that
  hosts its control set's knob passes the drawn value to that knob's runtime.
  - Its numbers do not move: the figure under the knob and each lane's percentage keep reading
    the real position. WebKitGTK showed the figure at 99 mid-sweep before that was separated,
    which broke the promise the other families keep.
- **Meters and progress bars.** Their position is `meterPosition` of `Meter.__value` or `value`,
  on a linear or decibel scale. `MeterRenderer`, and the meter forms and meter parts the anatomy
  draws, take the drawn value as the needle's or the bar's place, 0 to 1 of the scale. A sweep
  up and back is the power-up needle test. The meter draws no reading of its own; its labels are
  controls of their own, so nothing there changes.
- **Which controls.** `controlDrawsValue` takes the Macro, the Meter and the ProgressBar by type.
  `liveDrawnValue` says what each draws now, to start from and hand back to: the Macro's position,
  the meter's place on its scale, or a knob's or slider's signals. Every refusal now names the four
  families.
- **Their own animations.** These work as on a knob: the keyframe catalogue does not care which
  family it is.

Verified locally:
- `test/valueDrawnFamilies.test.js` (new): the families, and each one's live value, a decibel scale
  included;
- `scenePlayback`: the Macro and a meter sweep with a scene and hand back exactly, the Macro's number
  unchanged at the peak. A meter's own value animation plays from `ce.anim.play` and returns to its
  reading;
- `macroSetKnob`, `anatomyForms`, `panelMotion` and `animationDesigner`;
- WebKitGTK 2.52: the Macro 0.28 → 0.998 → 0.28 and the meter 0.72 → 0.997 → 0.72, the number holding at
  28.

## As built: pattern clips (2026-11-25)

Step 5a left pattern clips out: a pattern's scroll was set on its layer, and the timeline could not
reach it. It can now.

- **The place.** A clip may play on `Patterns.<name>`, one of the control's own background
  patterns. Only a keyframe effect plays there (`cleanClip`), and only its moves and fades show: a
  pattern has no fill or gradient of its own to recolour (`effectOnlyMoves`).
- **How it draws.** `sceneControlOutput` gives a pattern's clips as `patterns`, by name, beside
  `parts`, and `mergeKeyframeOutputs` carries them. `CanvasControl` hands them to
  `BackgroundRenderer`, and to the front `PatternLayers`.
  - Each pattern layer has a wrapper, `.pattern-clip`, between the layer and its movers. The
    clip's CSS animation plays there: its fade multiplies the pattern's own opacity, and its moves
    carry the scrolling tile, so the scroll goes on underneath.
  - The wrapper is always there, so a clip starting does not rebuild the movers and make the
    scroll jump.
  - These are HTML layers, not inside an SVG, so none of the WebKitGTK `foreignObject` rules
    apply. WebKitGTK draws the pulse held half way as Chromium does.
- **The library**, a **Pattern** category: fades in, fades out, rises in, pulse and flicker. Their
  target is `Patterns`, meaning the control's first pattern, unless the effect is dropped on
  another pattern's track. Any move from **Move** can be put on a pattern under **Plays on**.
  - On a control with no pattern the effect is refused, with the way to add one.
  - A paint effect is refused on a pattern track; words and values go to their own places.
- **Scripts.** `ce.anim.effect("Wave", "Pattern pulse")` goes on Wave's first pattern. A pattern is
  named by its path, `Wave.Patterns.pattern1`.
- **Scene presets.** A slot needs the patterns its clips play on, and a control without them does
  not fit it.

Left out: patterns on a control's parts (`Parts.<p>.Background.Patterns`). The Pattern tab can put
them there, but the timeline reaches only the control's own. (Built since: "As built: a part's
patterns on the timeline", below.)

Verified locally:
- `test/patternClips.test.js` (new): the place and what plays there, the library, a scene's output
  per pattern with nothing on the control itself, merging, a script's path, and a preset's needs;
- the browser checks:
  - `scenePlayback`: a script-started scene pulses Wave's pattern, running, and its scroll keeps
    running. A seek holds it paused half way;
  - `animationDesigner`: a Pattern effect on a knob with no pattern is refused with the reason, and
    on Wave it lands on `Patterns.pattern1`;
  - `panelMotion` and `effectsTab`;
- WebKitGTK 2.52: the pulse held half way, larger and fainter, its scroll running.

## As built: MIDI in as a scene trigger (2026-11-25)

The model's trigger list has always included "MIDI in", and step 5b built the others. It is built
now.

- **The trigger** (`cleanTrigger`, type `midi`): a note-on of a note or any, a controller `cc` going
  past `above`, or a program change to one program or any; on `channel` 1 to 16, or 0 for any.
- **A controller fires as it passes its point going up**, and not again while it stays above it: a
  sustain pedal held down sends the same value again and again, and each must not restart the scene.
  The reader (`createMidiTriggerReader`, `utils/sceneMidi.js`) keeps each controller's last value per
  channel, and an event carries where it was before.
- **Decoding** is its own, small and pure: the expression decoder the panel's bindings use drops a
  note-on's number and program changes, which a trigger needs. A note-on at velocity 0 is a release,
  as MIDI says.
- **Where it comes from.** Both surfaces hear MIDI through `latestMidiInputMessage`:
  `initDeviceProfileBridge` sets it in the editor and in the plug-in alike, after `ce.midi.interceptIn`'s
  filter. So `PanelPreviewSurface`'s existing subscription hands each message to the run store's `midi`,
  which reads it only while some scene waits on MIDI. `Player.svelte` needs nothing of its own;
  feeding it there too would have fired every scene twice.
- **The Designer** offers MIDI in among the triggers. Its fields are the message, the note by name
  (60 is C4, as elsewhere in CEditor), the controller and its point, or the program, and the channel.
  The scene list says it in words: "Note C2", "CC 64 past 63".

Verified locally:
- `test/sceneMidi.test.js` (new): the trigger read with defaults, what a trigger hears and what it
  does not, a note by number and channel, a controller passing its point once per press, the words,
  and the runtime starting only the scene a message is for;
- the browser checks `scenePlayback` (a kick drum's note starts its scene and another note does not;
  the pedal starts its own going down, not while held, and again after it is let up and pressed) and
  `animationDesigner` (the trigger set to a note, saved, and named in the scene list).

## As built: a clock heard on one part (2026-11-25)

The record's rule "a gesture is heard on the part picked, with the same path bar, or on the whole
control" was left out of step 5c's clocks. It is built now.

- **The clock** may name a `part` (`cleanClock`). A clock on the whole control stores nothing, so
  every clock saved before reads as it did. A value clock has no part: the value is the control's.
- **Where a part is.** `partRectOf` (`utils/sceneClock.js`) uses the part's layout and the control's
  size, through `resolvePartPixelRect`, the same sum the custom components lay out with. A part with
  no area of its own (no layout, or none in size) cannot be chosen.
- **Routing.** The runtime gives an input marked with a part to that part's clocks, and an unmarked
  one to the whole control's. The preview decides what to send, against the control as it is drawn,
  with its set applied:
  - the pointer, measured across the part, 0 to 1, and whether it is over it;
  - the wheel, only over the part;
  - a drag, to the parts it was pressed on. The press now carries where it was, in the control's
    pixels (`watchGesture`'s `onDrag`).

  The whole control's clocks hear everything, as before.
- **The Designer** has **Heard on** beside the clock's control, offering the parts with an area of
  their own. The scene list names the part: "Drag on Knock › Key".

Verified locally:
- `test/sceneClock.test.js`: a clock naming a part, but not a value clock; a button's key area and a
  point in its margin; the runtime moving only the clocks of the part an input was on;
- the browser checks `scenePlayback` (a drag pressed on Knock's margin moves nothing, the same drag
  on its key moves the scene 400 ms of 1,000) and `animationDesigner` (Heard on offers the control's
  parts, the choice is saved, and the scene list names it).

## As built: a part's patterns in front (2026-11-25)

Step 3 left one place out: a pattern set **in front of the content** on a part drew nothing, since
only the control drew its front patterns, and a part's background (through its own
`BackgroundRenderer`) drew only the ones behind.

`InteractivePartRenderer` now draws its background's front patterns after the rest of its content,
over its words and its picture. They are clipped to the part's shape: its traced outline where it
has one, and its corners otherwise, as its background is. A square part needs no clip, since the
layer's box is the part's and hides what spills over it.

Verified locally:
- `test/partFrontPatterns.test.js` (new): a front pattern drawn after a part's words and not behind
  as well, clipped to rounded corners; a pattern behind still before the words, with nothing in front;
- the browser checks `panelMotion`, `fromSelection` and `anatomyForms`, and the component harness's 96
  cases (the renderer draws every part).

## As built: a pattern's opacity, size and speed ease between states (2026-11-25)

Step 3 left these switching: a state that made a pattern fainter, larger or faster changed it at
once, and only its tint faded, on the control's colour timing. All four now ease on that timing.

- **Opacity** is a transition on the pattern's layer.
- **Size** is transitions on the painted area, its mask's tile and position, and the movers' tile.
- **Speed** cannot be a CSS transition. A running CSS animation given a new duration keeps its
  elapsed time, and so jumps to another place. A Svelte action on each mover (`steadyScroll` in
  `PatternLayers.svelte`) puts the scroll back at the same place in the new duration's terms, through
  the Web Animations API (`currentTime`). It then ramps the animation's `playbackRate` from the old
  speed to the new over the same timing. It picks the scroll itself out of `getAnimations()`, which
  also lists the size's transitions.
- **Where the timing comes from.** `PatternLayers` takes the control's or the part's colour timing as
  a prop and writes each transition into the same style attribute as the value it eases. The first
  version read it as a custom property (`--ce-colour-timing`, which `colourTransitionVar` now also
  sets). Chromium eased with it, but WebKitGTK 2.52 settled the new opacity at once in the panel.
  - The same CSS transitioned in WebKitGTK in every isolated reduction: the timing on the element or
    on its parent, set in the same write or before it, inline or in a stylesheet.
  - So the cause is in how the panel's writes interleave, likely a style read between the two
    writes, and not in the CSS.
  - Writing the timing beside the value removes the dependence on order. The variable stays as the
    fallback for a caller that passes no timing.

Verified locally:
- `test/transitionCss.test.js` (the timing variable);
- the browser check `scenePlayback`: Glow's pattern, made fainter, larger and faster on Hover with a
  600 ms colour timing. Mid-way it is fading and growing and its rate is easing; at the end it is at
  30 %, twice the size and the new speed, and its scroll never jumped. Also `panelMotion`,
  `effectsTab`, `animationTab` and `anatomyForms`;
- WebKitGTK 2.52, the same hover: opacity 1 → 0.86 → 0.54 → 0.3, tile 64 → 77 → 106 → 128 px, rate
  0.55 → 0.77 → 1, the place kept.

## As built: image fills that animate (2026-11-25)

Paint's last item, left out of step 3. A fill's background image now moves under keyframes, inside
its clip, while the control stays put.

- **Frames** may set `panX` and `panY` (percent of the box, ±200), `zoom` (0.1 to 10) and `spin`
  (degrees), kept in range by `cleanFrames` like the rest (`FRAME_IMAGE`).
- **The sixth channel**, `image` (`IMAGE_CHANNEL`), beside the four colours and the gradient. Its
  keyframes animate the picture's own `translate`, `scale` and `rotate`.
  - These are individual properties, so they add to the rotation and flips the image is set with.
  - No registered property is needed, unlike the gradient's.
  - A frame that pans writes both axes; one that only zooms or spins leaves `translate` out, so the
    pan eases through it.
- **Drawing.** `BackgroundRenderer` draws a moving image as its clip with the picture inside
  (`.bg-fill-paint.image`, which plays `--ce-kf-image`). That is the two-element form a rotated or
  flipped image already had, so the picture moves and the clip does not.
  - A control or a part with a moving image does not absorb its fill onto its content element:
    moving it there would move the words with it.
  - Both cases switch back when the animation is gone.
- **The editors.** The frames editor shows image pan, zoom and spin where the place paints an
  image (the Animation tab and the Designer's clip settings), or where a frame already sets one,
  as it does the gradient's.
- **The library** gains **Image drift** (a slow push in and pan over six seconds) and **Image spin**
  (a turn over eight), under Paint.
- **Scenes** carry the channel like the others (`sceneControlOutput`, `mergeKeyframeOutputs`).

Verified locally:
- `test/imageMotion.test.js` (new): the frames and their limits, the channel's keyframes and value,
  a spin-only frame leaving the pan alone, and the library's drift in a scene with nothing on the
  control itself;
- `test/keyframeAnimation.test.js` and `test/gradientPaint.test.js`, updated for the sixth channel's
  variable;
- the browser checks `scenePlayback` (a script-started drift plays on the picture and not the label,
  and a seek holds it half way, zoomed part way), `panelMotion`, `animationTab`, `effectsTab`,
  `animationDesigner` and `anatomyForms`;
- WebKitGTK 2.52: the drift held near its end, scale 1.149 and pan −4 % −3 %. The checker image moved
  inside the label's border while the label and its words stayed put.

## As built: text effects on a knob's own words (2026-11-25)

Step 2 left out "text drawn by a slider's handle label or a control's own anatomy (a knob's tick
labels)". A knob has no words of its own: its name, value and unit are Labels beside it. What it
draws itself takes the text effects a Label takes, from the same engine (`utils/anatomyWords.js`
over `textEffects.js`).

- **Where.** The scale's numbers (`Parts.tickNumber`) and ticks (`Parts.tickMajor`, `tickMinor`),
  drawn in the knob's SVG, and the labels on a slider's handles (`Parts.labelStart`,
  `labelCurrent`, `labelEnd`), which are HTML. **Plays on** already offered these places; nothing
  drew an effect there.
- **One piece a mark.** On a scale each number or tick is one piece, round it in order, whatever
  the split, because a scale's pieces are its marks; **Whole** plays them together.
  - A typewriter writes 0 2 4 6 8 10 round the dial; an explosion gathers the numbers in from all
    sides.
  - Ticks drawn as lines or dots take an effect too: a scale lit a tick at a time.
  - The second scale's ticks follow the first's of their kind.
  - Handle labels are cut as a Label's words are.
- **Drawing a mark in an effect.**
  - It paints with `currentColor`, its colour in `color`, so the engine's colour keyframes (a
    typewriter's arriving colour, a shimmer's light) reach SVG as they reach HTML.
  - It moves about its own box (`transform-box: fill-box`), not the drawing's.
  - The part's opacity goes on a group around it, so the effect's own fades run to full and land
    on that opacity rather than snapping to it at the end.
  - A roll or a push clips each mark to a box about itself, as a Label's box clips its words: an
    SVG `clipPath` (`markClipBox`, from the number's size and length or the tick's ends).
  - A mark with no effect is drawn exactly as before.
- **Where an effect is put.**
  - A text effect dropped on a knob in the Designer goes to its numbers, else its numeral ticks,
    its handle labels or its plain ticks, whichever it shows (`sliderWordsPlace`).
  - Where it draws none, the Designer says why.
  - The Animation tab marks a text effect aimed at the knob's own words, at a part that draws none
    (its cap, its title label) or at numbers it does not show as doing nothing, with the reason
    (`sliderWordsRefusal`, reason `no words`).
  - A part added to a knob is drawn as a part, words and all, and is left alone.
- **Found on the way, and fixed: `ce.anim.seek` landed late after a run.** A CSS animation paused
  by its play state keeps the time it has already run, and a new delay counts from there. So a seek
  into a running or finished scene showed it later by the time it had played: 2 s into a 6 s drift,
  a seek to half way showed 5 s. A seek now makes the scene's animations afresh (the other phase),
  paused from their first moment at the point sought. A seek from an earlier hold keeps them, since
  an animation paused since it was made has run no time of its own.

Left out: a knob drawn as a form (`Core.controlForm`, ControlAnatomy) and a knob carried inside a
component's part. Both draw their scales elsewhere, and neither plays these effects yet. (Built
since: "As built: text effects on a knob form's words, and on a knob in a part", below.)

**Scripts too (a commit of its own, after).**
- `ce.anim.effect` put a text effect only on a control's own words, so
  `ce.anim.effect("Cutoff", "Typewriter in")` was refused although the Designer now plays it on the
  knob's numbers.
  - The knob alone now goes where the Designer puts it, and a part's words (`Cutoff.tickNumber`,
    `Strip.band`) are accepted.
  - The refusals are `sliderWordsRefusal`'s, so a script hears the same reason the Designer gives.
- **Found on the way, and fixed: every script text effect lasted 600 ms.**
  - `textSpanFor` summed a library effect's stagger and duration, which it does not carry (it names
    only the effect and the way), so the sum was NaN and the one-off scene fell back to 600 ms.
  - A typewriter over a long label was cut off, and `done` came before its last letter.
  - It now reads the effect with its defaults, and counts a scale's marks (`sliderMarkCount`)
  rather than its letters.
- Held by `test/sceneScripts.test.js`: six numbers at 525 ms, eleven ticks at 750, "Hello" at 480,
  and a knob's cap refused with the reason.

Verified locally:
- `test/anatomyWords.test.js` (new):
  - which words a knob shows, and where a dropped effect goes;
  - the refusals;
  - one piece a mark, and Whole;
  - the clip boxes;
  - a scene clip reaching the part;
  - the knob rendered with effects on its numbers, ticks and a handle label;
  - the Animation tab's reason.
- `test/sceneRuntime.test.js`: a seek into a run, after a finished play, and from a hold.
- The browser checks:
  - `scenePlayback`: a script-started typewriter on a knob's numbers, held at 100 ms with three
    typed and three to come, in the part's colour; a roll held half way, each number part way up
    inside its own box;
  - `animationDesigner`: a roll dropped on a knob lands on its ticks;
  - `panelMotion`, `animationTab`, `anatomyForms` and `macroSetKnob`.
- WebKitGTK 2.52: the same two holds, the opacities and the transform as in Chromium, and
  screenshots with the rolled numbers cut by their boxes.

## As built: a part's patterns on the timeline (2026-11-25)

Pattern clips (above) reached only a control's own background patterns. The Pattern tab can put
patterns on a part too (a component's stripe, a panel's band), and a clip now plays on those.

- **The place** is `Parts.<part>.Patterns.<name>`, keyframes only, as on the control's own
  (`PATTERN_PLACE` and `patternPlace` in `sceneFormat.js`). The timeline names it by the part
  (**band › Pattern › Pattern 1**).
- **What is offered.** `patternPlacesOf` lists the control's own patterns first, then each part's.
  - A Pattern effect dropped on the control goes on its first pattern, or a part's first when it
    has none of its own.
  - Plays on lists them all.
  - A part the control's own renderer draws (a knob's, a button's, a meter's anatomy) is not
    offered. Those draw a pattern of their own kind, or none, and a clip there would play on
    nothing.
- **Drawing.**
  - A scene's output gains `partPatterns`, part → pattern name → animations, merged as the rest
    are.
  - CanvasControl hands each part its own to InteractivePartRenderer, which gives them to its
    BackgroundRenderer and its front PatternLayers.
  - The clip's animation plays on the pattern's clip wrapper, as the control's do, so the scroll
    goes on underneath and the part itself does not move.
  - A part with a pattern is never baked into the static SVG (`staticPartBaking.js`), so it is
    always there to animate.
- **Scripts** name a part's pattern as `Strip.band.Patterns.pattern1` (or `Strip.Parts.band…`).
  A Pattern effect on a control with no pattern of its own goes on a part's first.
- **Scene presets** ask for the part and its pattern (`needs.parts`, and `needs.patterns` as
  `band.pattern1`), and a control without them is refused with the pattern named.

Verified locally:
- `test/partPatternClips.test.js` (new):
  - the place and what plays there, and its label;
  - the order things are offered in, and that a button's key and a knob's cap are not offered;
  - a scene's output per part, with nothing on the part or the control, and through two merges;
  - script paths;
  - a preset's needs and its refusal.
- The browser checks `scenePlayback` (a script-started pulse on Strip's band's pattern: the
  pattern's clip animating, its scroll running, the label still, held half way by a seek) and
  `animationDesigner`.
- WebKitGTK 2.52: the same hold, at -0.4 s with the scroll running. The screenshot shows the band's
  wave fainter and larger and the label unchanged.

## As built: scene presets as files and carried by a panel (2026-11-25)

The scene presets' left-out item. A scene preset now has an animation preset's two other homes.

- **A file of its own, `.cescene`.**
  - What a preset is, read and checked, and written to and read from its file, moved to
    `utils/scenePresetFormat.js`. It imports only the scene format, which imports nothing, so a
    panel can read the presets it carries where only plain Node runs: the export tools load
    `panelModel.js`, as `animationPresetFormat.js` is kept for the same reason.
  - A file that is not JSON, not a scene preset, from a newer CEditor, too large, or with nothing
    playable in it, is refused with that reason.
  - It goes through the typed-document route a `.ceanim` takes: a native dialog in the app (one
    more kind in `typedDocumentKind`, `ValueTreeBridgeHandlers.cpp`), a download and a file input
    in a browser.
- **This panel.**
  - `panel.scenePresets` is carried in the document, checked as it is read (`scenePresetsOf`), and
    written only when there is one (`panelModel.js`). A broken one is ignored when the panel opens
    and dropped when it is saved.
  - A panel needs no copy to play what a preset made, which is an ordinary scene. Carrying one is
    for handing the preset on, so it is a choice: **Carry on this panel**, or an import there.
- **The Designer's Scenes.**
  - Each card says where its preset lives: **Built in**, **Mine** or **This panel**, and
    **· on this panel** when the panel carries a copy of one of yours.
  - The picked preset's panel has **Export…**, **Carry on this panel**, **Keep in my library** (for
    one only the panel has), and **Remove** or **Not on this panel**.
  - **Import…** heads the list.
  - Panel commands take the Designer's own panel by id, which need not be the active one.
- **Found on the way, and fixed: undo could not take back a panel field that was new.**
  - A panel restore spread the snapshot over the live panel. A key the snapshot did not have, such
    as `animationScenes` on a panel that had none, was left in place.
  - So the first scene the Designer added to a new panel could not be undone, nor the first
    animation preset or text style a panel carried, nor the first scene preset.
  - A restore now drops what the snapshot does not have, and keeps the fields kept out of history
    (`OUTSIDE_PANEL_HISTORY`: id, file path, background images…).
  - Held by `test/history.test.js`.

Verified locally:
- `test/scenePresetFiles.test.js` (new):
  - a .cescene round trip and every refusal;
  - a panel carrying one through undo, a save and an open, with a broken one ignored and dropped;
  - the library's order and places;
  - keeping one a panel carries, and removing yours while the panel keeps its copy;
  - importing into the library and the panel.
- `test/history.test.js`: a new field undone, the file path left alone, redo.
- `test/exportToolsPlainNode.test.js`.
- The `animationDesigner` browser check: Export downloads a .cescene of the preset; Carry puts it in
  the saved panel and the card says so; Import through the file picker adds one.
- The C++ change compiled with GCC (`-fsyntax-only`, as `CLAUDE.md` gives it). Not run: MSVC, which
  CI's Windows build gives it, and the app's own file dialogs.

## As built: previews on the library cards (2026-11-25)

The record had each library card show "a preview recorded from the stage". Built as stand-ins
instead, with the owner's go-ahead.
- **Why not a recording.** It would be pictures of one control at one size, and out of date the
  moment the engine changed. It would also be blurred on a high-density screen and have to be
  stored with every preset.
- **What a stand-in is.** Something small of the kind the effect plays on, with the effect itself
  played on it through the engines a control uses.
- **The four stand-ins** (`utils/effectPreview.js`). An effect is a one-clip scene on a stand-in,
  read by `sceneControlOutput` exactly as a control reads a scene.
  - **box**, for a move or a paint: the box moves, its fill is painted (a colour, or a gradient
    turned and shifted through the registered gradient properties), an image under it pans and
    zooms, and its word is coloured;
  - **word**: "Text", cut and played as a Label's words are;
  - **pattern**: a framed box whose striped pattern moves and fades while the frame stays still;
  - **ring**: a knob's ring, drawn a frame at a time by `valueEffectAt` from a live value of 0.35.
  - A transition has none: what it eases is a state change, which a stand-in does not have.
- **When it plays** (`EffectPreview.svelte`).
  - Only while its card is pointed at or has focus. It then plays again after a 0.7 s rest, a new
    phase each time so the CSS animation starts afresh. Otherwise it is still: a library of
    forty-odd cards is not forty-odd running animations.
  - With reduced motion it is always still.
  - It counts nothing against the panel's ten loops: it is the editor's, not the panel's.
- **Where.**
  - The Designer's effect cards (the built-in effects and Mine).
  - Its scene preset cards. These have one stand-in a slot (the first three), each at its first
    clip's start; for a preset that repeats, three of its one slot, each a stagger after the last,
    so Knobs sweep in sweeps three rings.
  - The Animation tab's preset library rows, through `effectFromPreset`. A preset of transitions
    keeps an empty space so the names line up.

Verified locally:
- `test/effectPreview.test.js` (new):
  - every library effect's kind;
  - a move on the box, an image under it, a gradient on the fill;
  - a text effect's pieces and delay;
  - a scene preset's stand-ins and period;
  - still at rest when drawn.
- The `animationDesigner` browser check: Pop's box and the typewriter's letters animate only while
  pointed at, pointing away stops them, the sweep's ring climbs past 0.35, and Knobs sweep in has
  three stand-ins that play together.
- WebKitGTK 2.52: the same three cards play, the ring at 0.925 half a second into its sweep.

## As built: the Values tab on the Designer's script calls (2026-11-25)

The scripting section's "The Values tab offers library effects and presets, each with its preview,
for an effect's name, and the path bar for a target".

- **Four value kinds** in the contract (`panelApi.js`), read by `scripting/animValueKinds.js`, a
  module of its own so the other value kinds do not take the scene model with them.
  - `animEffect`, `ce.anim.effect`'s effect: the library's effects and the panel's presets, which
    are the names the runtime finds.
  - `swapEffect`, `ce.anim.swap`'s: the seven text effects.
  - `scene`, `ce.anim.seek`'s and `ce.anim.play`'s name when it is alone: the panel's scenes. With
    an animation after it, it is still a control.
  - `animTarget`, `ce.anim.effect`'s target.
  - Each is a choice, and each says the runtime's refusal before the script runs, with the nearest
    name.
- **Effects, each with its preview.**
  - The written effect is shown in its row on its stand-in (`EffectPreview.svelte`), playing while
    the row is pointed at.
  - With the caret in it, the library is under the row as cards, each playing while pointed at, and
    a click writes its name. A native dropdown cannot hold a preview, so the cards are beside it,
    not instead of it.
- **A target.**
  - Built as a dropdown of the control's places as full targets (`Cutoff`, `Cutoff.Value`,
    `Cutoff.tickNumber`, `Strip.band.Patterns.pattern1`), named as the timeline names them
    (`targetLabel`).
  - The path bar was the record's word. But its keyframe tree offers the box and the parts, not a
    control's words, what its value draws or its patterns, which a script's target can name.
  - The dropdown is the Designer's own **Plays on**, which lists exactly those.
- **Completions.** Ctrl+Space in the code offers the same choices, as for every choice kind.

Verified locally:
- `test/animValueKinds.test.js` (new): each reader's choices, finding and refusal, the cards
  previewable, a target's places, and the calls read through `readStatement`.
- `test/scriptValues.test.js`: the kinds the sidebar reads.
- The `valuesSidebar` browser check: the effect's row previewed, the library's cards under it, Pop
  playing while pointed at and written by a click, the target offering Cutoff's places.

## As built: timeline markers (2026-11-25)

The scripting section's last row: "Timeline markers: call an action registered with
`ce.core.action`", panel window.

- **The data.** A scene may carry `markers: [{ id, at, action }]` (`sceneFormat.js`
  `cleanMarkers`): a moment in ms within the scene and an action's name. They are kept in time
  order, at most 64, and none leaves no key.
  - One whose action is not written yet is kept, and calls nothing: a marker someone is still
    naming.
  - Scene presets do not carry markers: an action is a panel's own scripts'.
- **When it calls** (`sceneRuntime.js`, `onMarker`). As a play passes it:
  - a timed play, at each marker's moment, every time round a loop. A play cut short (restarted,
    sought, gone) calls none of the rest.
  - a scene a gesture drives, as its clock moves forward past one: the hand, the ease after it, or a
    script that is its clock with `ce.anim.seek`. Going back passes none, so a hand rocking the
    scene to and fro does not call an action each time.
  - with reduced motion, all at once and in order, as the scene jumps to its end: the motion is
    skipped, not what the scene does.
  - a scene held where a seek put it, none.
  - An action that throws does not stop the scene.
- **What it calls.** The live surface (`PanelPreviewSurface`, so the editor's Preview and the
  plug-in) hands each one to `runMarkerAction` (`panelRuntime.js`). That calls it as `run()`
  would: an action registered with `ce.core.action`, or a function a script defines by that name.
  - One no script defines is said in the console in the scene's words ("Scene "Cues": a marker calls
    "nobody", and no script defines that action. The actions: …"), not `run()`'s.
  - The Designer's own stage calls none: there a scene moves only under the playhead.
- **The Designer.**
  - **+ Marker** puts one at the playhead, naming the panel's first registered action if there is
    one (`scriptNames.js` `defines`).
  - Its flag on the ruler is picked by a click, moved by a drag (snapped as clips are), and taken out
    by Delete.
  - Picked, its settings stand where a clip's do: its time, **Calls** (with the panel's actions
    offered), and Remove.
  - A flag with no action is grey.

Verified locally:
- `test/sceneMarkers.test.js` (new):
  - the data's order and bounds;
  - a timed play at each moment, an unnamed marker silent;
  - loops, a play cut short, a held scene;
  - reduced motion all at once and after the call returns;
  - a clock forward and back, a script's seek;
  - an action that throws.
- The browser checks:
  - `scenePlayback`: a script-started scene calls `lights` at about 100 ms and `beam` at about
    400 ms, registered by a script, and its third marker's unknown action is said once in the
    console;
  - `animationDesigner`: + Marker at a quarter of the ruler, named, dragged to half way, and
    deleted.

## As built: text effects on a knob form's words, and on a knob in a part (2026-11-25)

The knob-words item's two left-out cases.

- **A knob drawn as a form.** A form is set on a knob and not converted to parts, or is one of the
  twelve illustrated designs. It prints no scale numbers or handle labels. Its words are other
  ones, and `anatomyWords.js` now knows them (`knobFormOf`, `FORM_TICKS`):
  - its **readout**, under `labelCurrent`, wherever the form draws it: in `ControlAnatomy` and the
    four design components (`PhysicalAnatomy`, `AdditionalAnatomy`, `SculptedSynthAnatomy`,
    `SynthExpansionAnatomy`). It is played whole, as SVG text plays an effect (a piece of a line of
    SVG text cannot be moved), and painted with `currentColor` so the effect's colour reaches it.
  - its **ring of ticks**, under `tickMajor`, on the five classic forms that draw one (pointer, halo,
    skirt, vernier, scallop): one piece a tick, round it in order, through `markPieceStyles` as a
    parts-drawn knob's ticks are.

  A text effect dropped on such a knob goes to its readout first, then its ticks. Anything else (its
  numbers, a handle label) is refused with what the form does draw, and that Convert to Parts gives
  it the rest. A script's span counts the form's ticks, its divisions and one.
- **A knob carried by a component's part.** The scene addresses the part, one level down, not the
  knob's own parts inside it. So an effect on that part plays on the carried knob's first words:
  its numbers, else its ticks or its readout, as an effect on the knob itself would
  (`InteractivePartRenderer` hands it to the knob's `SliderFamilyRenderer` or `ControlAnatomy`).
- **Clipped as a parts-drawn knob's marks are** (a commit of its own, after). A roll or a push on a
  form's ticks or readout moves each through a box about itself (`markClipBox`).
  - The clip is on a group that stays still, with the tick or the text moving inside it; a clip on
    the moving element would move with it.
  - The group carries its own `clipPath`. Chromium and WebKitGTK 2.52 both clip by a `clipPath`
    inside the group that names it.
  - A knob's readout is wrapped where an effect clips it, in `ControlAnatomy` and in the four design
    components. A meter's or a button's reading is not.
  - With no effect the markup is as it was.
  - Held by `test/anatomyWords.test.js`: thirteen ticks in thirteen boxes, a disc's readout, an
    illustrated design's, a typewriter clipping nothing.
  - The `scenePlayback` check holds a roll on the Dial's readout half way, inside its box.
  - Screenshots in both engines show the readout cut at the box's edge on its way up.

Verified locally:
- `test/anatomyWords.test.js`: a form's words and their order, its refusals, its tick count; a
  pointer form's thirteen ticks played a piece each, a disc's readout whole in `currentColor`; a
  carried knob's numbers played from its part's effect.
- The browser checks `scenePlayback` (the Dial, a disc form, takes a script-started typewriter on its
  readout), `anatomyForms` and `macroSetKnob`, and the component harness's twelve knob and slider
  cases.
- WebKitGTK is not run again: the readout and ticks are SVG elements with a CSS animation and
  `currentColor`, which the knob's scale numbers already showed it draws.

## As built: several clips on one place (2026-11-25)

A bug, found while recording demo GIFs: a second clip on the same place of a control hid the
first. Fade in, then fade out: the fade in was never seen. Type the words in, then out: they sat
there in full until the out began. The Designer's stage showed it as Preview and the plug-in did.

There were two causes.
- **A clip's held first frame.** Every clip holds its first frame before it starts (`fill: both`),
  so a control that fades in at 1.2 s is not seen before it. The second clip held its first frame
  too, from the scene's start, and came later in the element's animation list. So it won over the
  first.
- **Words draw one text effect at a time.** Each renderer drew the last text item it was given, so
  the out was drawn and the in never was.

The rule now is the one value clips already followed (`valueDrawn.js`): **the clip that started last
decides.**
- **Keyframes, colours, patterns** (`sceneControlOutput`): an element's clips are laid down in the
  order they start. A clip that moves a property an earlier clip on that element already moves
  (opacity, translate, scale, rotate; a paint colour; a gradient's turn or shift; a picture's pan,
  zoom or spin) holds only its last frame (`forwards`). The earlier clip holds until it takes over.
  A clip that moves nothing an earlier one moves still holds its first frame. So a pulse at 0 and a
  fade in at 1.2 s leave the knob unseen until 1.2 s, as before.
- **Text.** Of a run of words' text clips, the one that has started is drawn, or the first, which
  holds its first frame until it starts.
  - Posed, the playhead says which.
  - While a scene runs, `CanvasControl` moves the words on at each later clip's start
    (`textSwitchTimes`). It counts from when it first saw the play, as the play's CSS animations
    do, and starts the new clip's animation from that moment, so a late timer starts it that much
    in.
  - Merging the clips into one animation per letter was the other way. It was dropped: a push
    moves by its piece's own width and a wipe clips its piece's own box, so a whole-word wipe after
    a letter-by-letter typewriter would have drawn wrong.

Verified locally:
- `test/sceneOverlap.test.js` (new): fade in then out, clips out of order in the scene, properties
  that meet and that do not, colours, a gradient's two properties, patterns, and text posed and
  running.
- The browser check `scenePlayback` has a label that fades in then out while its words type in then
  out. Without the fix it fails on both halves.
- The browser checks `animationDesigner`, `animationTab`, `panelMotion`, `anatomyForms` and
  `macroSetKnob` pass.

## As built: two text effects, Part and Reel (2026-11-25)

Two effects after the first seven, asked for with the film-themed panels (The Shining's elevator,
The Matrix's decoding title). Each one is in the library's In and Out, and in scripts' swaps.
- **Part** (`textEffects.js`). The words open down their middle: the first half of the animated
  pieces moves one way and the rest the other, each half travelling into the edge of the box. In,
  the halves close.
  - Each half travels `--ce-part-reach` and a letter more. A control's text sets that to the
    control's width, and a part's text to the part's. Elsewhere it is 3em.
  - The halves move together (no stagger).
  - Pieces of the first half are variant 0, the rest variant 1.
- **Reel.** Each letter is a window one line high (`REEL_WINDOW`, `height: 1lh`) on a column: the
  letter, then **Spins** glyphs from its own list (**Through**) or `REEL_GLYPHS`, seeded per control
  and piece.
  - Going in, the column rolls down from its last glyph onto the letter, staggered 70 ms. Going
    out, it rolls up off the letter and fades.
  - The letter is at the top of its column, so a window at rest shows it. An "in" holds no frame
    after its run (fill `backwards`), so the column falls back to where it was laid out: with the
    letter at the bottom, a finished reel showed a random glyph. WebKitGTK showed this first.
  - Three places draw a piece of words as HTML, and each draws a reel's letter as its window:
    `CanvasControl` (a control's words), `InteractivePartRenderer` (a part's) and the library's
    previews. Everywhere else (SVG marks, a readout, words drawn whole) a reel rolls the piece up
    into place instead (variant 1), so it never draws wrong.
- The clip editor offers a Reel's **Spins** and **Through**. The editor manual and the scripting
  manual name both effects.

Verified locally:
- `test/textEffectsPartReel.test.js` (new): the doors' halves and their poses, a reel's columns,
  seeded and with its own glyphs, the window and the fallback, and the previews.
- The browser check `scenePlayback` holds a Part half way, each half on its side. It holds a Reel
  half way, each letter in a one-line window with its column part way down, and at the end, each
  window on its letter.
- WebKitGTK 2.52 under Xvfb shows the same: the doors at ±102 px half way and ±132 px at the end,
  windows 14.4 px high, every window resting on its letter at the end.

## As built: the Film Festival, and a moving control covers where it goes (2026-11-25)

**The Film Festival** (`CE/panels/Film Festival/`): eight small panels, each a homage to a film's
title sequence and a tour of one corner of the Designer. The owner asked for them as a fun way of
showing what is possible, not as practical presets.
- **Terminator:** letters stamped in, a glint along the metal, a red eye, a HUD typing.
- **Jaws:** a fin crossing, the sea's pulse quickening, the letters surfacing through the waterline
  at the foot of their own box.
- **The Shining:** elevator doors part, the word with them (Part), and the red pours in.
- **Back to the Future:** the needle climbs, the readout rolls to 88 (Reel), a flash, fire trails.
- **The Matrix:** glyph rain on three layers (picture tiles as patterns), the title decoding (Reel).
- **Vertigo:** the dolly zoom, a spiral turning and pushing in while its frame pulls back.
- **Psycho:** bars slash in from both sides and out the far side (two clips on one place each), the
  title wipes in, then splits (Part).
- **Mission Impossible:** a spark runs the fuse, and each knob lights as it passes.

Each film is one scene, played when the panel opens and looping, from library effects and frames;
nothing needs a script. The looks are plain type and shapes, not any film's own lettering or
artwork. The films are written in `scripts/filmFestivalPanels.js`, and the files are generated by
`scripts/export-film-festival.mjs` (`--check` says when they are stale), which
`test/filmFestival.test.js` holds them to.

**Found building The Shining, and fixed: a still control a scene's control moves under was drawn
beneath it.**
- The preview folds inert controls into a still ground, beneath every live one (`planSceneryFold`).
  It folds a control only where nothing live covers it, so the document's order still holds.
- "Covers" was a control's own box. A control a scene moves covers more than that: everywhere it
  goes. The walls either side of the doorway are inert Labels after the doors in the document, and
  clear of the doors' boxes, so they were folded and drawn under the doors as the doors slid
  behind them.
- `sceneMoveReach` (`sceneFormat.js`) now gives, for each control a scene moves whole, how far its
  frames take it each way, the largest scale it reaches, and whether it turns. The fold widens such
  a control's box by that before deciding what it covers. A turn counts as growing to the box's
  diagonal, even a full one, which leaves the box on the way round.
- Words, patterns, pictures and what a value draws move inside their own control, so they do not
  count.

Verified locally:
- `test/sceneFoldReach.test.js` (new): the reach of moves, scales and turns, and the fold with and
  without it, down to the preview's paint plan.
- `test/filmFestival.test.js` (new): the files are the script's, each opens, and its scene keeps
  every clip, each on a control it has.
- Each film recorded frame by frame in Chromium, its frames checked by eye.

## As built: the Film Festival's second reel, and each control stacks as one (2026-11-25)

**Fourteen more films**, the owner having asked for more and not to hold back. Each one leans on
something the first eight did not:
- **Star Wars:** a title falling away into the stars, then a crawl of eight lines, each rising and
  shrinking towards the middle, staggered, so together they read as text sliding into the distance.
- **Blade Runner:** rain as two scrolling picture patterns, a neon sign stuttering alight, then
  catching the other gas (Shimmer), a searchlight sweeping the haze.
- **Tron:** light-cycle trails typed in box-drawing lines, one from its far end, one turning a
  corner as a typed column, a derez (Explode out), the title wiped in.
- **Jurassic Park:** footsteps, each ring in the cup wider and each shake harder than the last.
- **Close Encounters:** five lamps play five notes twice, under a ship whose lights chase round it.
- **Indiana Jones:** each leg of a route typed along a label turned to lie along it, a plane flying
  it on one keyframed path, each city named as it lands.
- **Groundhog Day:** 5:59 flips to 6:00, a Reel of one spin through the digit that was there.
- **Alien:** a tracker's sweep and pings, blips closing in, a range rolling down, the title gathering
  a letter at a time out of order.
- **The Wizard of Oz:** a sepia overlay and a door; the door opens and the colour comes in through it.
- **Ocean's Eleven:** a 40-bulb marquee chasing, three slot reels stopping one after another on sevens.
- **2001:** the earth climbing over the moon and the sun over the earth, radial gradients all.
- **Speed:** the one film on a real control's value: a knob's needle on a value clip, kept above
  fifty, nearly not.
- **Inception:** frames falling away inside frames, a spinning top, a cut to black before it falls.
- **Top Gun:** the horizon banking, brackets closing on a target, LOCK.

The film helper's labels now take alignment, letter spacing, line height and rotation, written where
the inspector keeps them (`Text.Position.justification`, `Text.Font.letterSpacing`,
`Text.Multiline.lineHeight`, `Transform.rotation`).

**Found building Inception, and fixed: a Label's words showed through a later control laid over it.**
- Inside a control its words sit at `z-index: 2`, a part's frames at their own. `.canvas-control`
  set no z-index and nothing else that makes a stacking context, so those layers joined the
  surface's stacking. They painted over every later control drawn above them. Inception's cut to
  black kept its title.
- The fold hid it for still controls only where both were folded: two plain overlapping Labels on
  a live surface showed it, as did any live Label under a live cover.
- A control is now a stacking context of its own (`.stacks-alone`, `isolation: isolate`), in the
  document-order band, still with no z-index (SceneryGround's comment says why there is none). A
  control's own blend mode sits on that element, so it still blends with what is behind it.
- **Except a control with a layer inside that blends** (`blendsThroughControl`, `effectsCSS.js`): a
  part's blend mode, a gradient's, a picture's, a pattern's, or one a state sets. Such a layer has to
  reach what is behind the control. The first cut isolated every control, and the browser check
  `pictureColour` caught what that does to a knob imported from a Blender PSD. Its light and shadow
  layers (multiply, color-dodge, plus-lighter) blended with nothing, and its corners went white
  where the panel should show. Those controls draw as they always did, words leaking included.
  Every control as it is made, and every Film Festival control, stacks as one.

Verified locally:
- The browser check `scenePlayback` lays a red Label exactly over another's words and samples the
  pixels where the words are. Without the fix 935 of 1,920 are not the cover's red; with it, none.
- `pictureColour` passes again: the imported knob's corner shows the panel after a recolour.
- `test/controlStacking.test.js` (new): every control type as made stacks as one. A gradient, a
  pattern or a state's blend keeps a control out, and its own root blend does not. The PSD knob
  blends through, and every Film Festival control stacks as one.
- `test/filmFestival.test.js`: the second reel's value clip on a real knob, the one-spin reels, the
  typed trails and the slot reels.
- Each new film recorded frame by frame in Chromium, its frames checked by eye.

## As built: the Song Book (2026-11-25)

After the films, the owner asked what songs could do, and chose the fun half of the answer: panels
named after songs, not a lyrics track. **No lyrics.** A song's words are its own, so each panel
carries its title, drawings made for it and motion, and nothing sung. The three traditional songs
keep to their shape (a round, a countdown, a ride), not their words. `test/songBook.test.js` holds
every panel to its title and a few words of its own at most.

Fifteen panels in `CE/panels/Song Book/`. Songs have a tempo and films do not, so two of them follow
something other than the clock, which no film did:
- **Every Breath You Take:** two eyes that follow the pointer. A scene driven by `pointerX` over a
  panel-sized Label laid on top of everything, on a spring, with a blink by the clock beside it.
- **Blue Monday:** a step sequencer of 64 lamps and a playhead, a scene of one bar started again on
  every fourth beat of the transport. With the transport stopped, only the title and a hint play.

The rest, each leaning on one corner:
- **Paint It Black:** pads turning black in turn (`fill` frames).
- **Purple Rain:** rain as two picture patterns, puddles rippling.
- **Here Comes the Sun:** night lifting off a dawn gradient, a band of light waking five Knobs as it
  passes, each rising to its value (value clips).
- **Under Pressure:** a Meter forced into the red in surges, the plate shaking harder each time.
  The Meter is pinned to the default set (`Core.controlSetId`), which draws it as a long segmented
  bar; carbon-pro draws a meter as a small LED strip.
- **Stairway to Heaven:** steps lighting one by one, a radial glow growing from the top step until
  the panel is white.
- **Another Brick in the Wall:** 57 bricks dropped row by row.
- **Ring of Fire:** a chase round 22 flames, a Knob's arc sweeping in the middle.
- **Video Killed the Radio Star:** a radio tuning, its needle and knob together, until a television
  clicks on to static and grows over it.
- **99 Luftballons:** ninety-nine balloons rising, then popping one at a time.
- **Bolero:** one figure repeated, a row of lamps joining each time round, to a flash.
- **Row, Row, Row Your Boat:** four boats setting off one after another, a round.
- **Ten Green Bottles:** a bottle falls each verse, the count rolling down.
- **Daisy Bell:** a bicycle made for two crossing a meadow, daisies opening behind it.

The two collections share `scripts/festivalKit.js`: the panel maker (now with several scenes, a
clock or a beat trigger on each), the Label helper, the paint, and the seeded drawings. The films
moved onto it unchanged, which their `--check` confirms byte for byte. The songs are written in
`scripts/songBookPanels.js` and exported by `scripts/export-song-book.mjs`.

Verified locally:
- `test/songBook.test.js` (new): the files are the script's; each opens with every clip, in every
  scene, on a control it has. The pointer scene and the beat scene are what they say. Every title
  is its song's name, and no Label says more than twelve words.
- Each song recorded frame by frame in Chromium, its frames checked by eye: the eyes following a
  moving pointer, and the sequencer playing from a running transport at 120 BPM.

## As built: Mechanisms and the Gallery (2026-11-25)

Asked for a wide range of showcases, the owner chose two collections from a list of ten. Every
drawing is made for these panels. The Gallery's compositions are in the manner of their movements,
and none is a particular work.

**Mechanisms** (`CE/panels/Mechanisms/`): things that turn, mesh and chain, each moved by something
other than the clock alone.
- **Gear Train:** five gears meshed at their teeth ratios on a scene driven by the Drive knob's
  value. Each gear's drawing starts turned so that one of its gaps meets the other's tooth, and each
  turns the other way from the one before, by the ratio of their teeth.
  - The knob is set to drag up and down, a knob's height for its whole range. By default a knob
    turns by the angle of the pointer about its middle, which a straight drag barely moves.
- **Tape Machine:** a scene on every beat turns each reel a third of a turn. A three-spoked reel
  joins up, so the reels turn steadily for as long as the transport runs. Two Meters swing and the
  record lamp blinks on the beat.
- **Music Box:** a pinned drum (a scrolling pattern), ten comb teeth plucked in a tune of sixteen
  steps, the key unwinding.
- **Domino Run:** three scenes chained by markers. The dominoes stand up and fall, and the last
  marker's action plays the ball rolling down the ramp. The ball's marker rings the bell, and the
  bell's marker starts the dominoes again. The panel's script is three `defineAction` lines, each
  calling `animatePlay`.
- **Clockwork:** a clock that tells the real time. Each hand is a scene of one turn that nothing
  plays; the panel's script holds each with `animateSeek` at the time and calls itself again a
  second later with `after`. A pendulum swings by the clock beside it.

**The Gallery** (`CE/panels/Gallery/`):
- **Bauhaus:** primary shapes fly in, settle into one composition, cross to a second, and come back.
- **Primary Grid:** black lines drawn out from their middles, cells taking red, yellow and blue in
  turn.
- **Op Art:** two fields of rings, one circling over the other, so the moiré moves. Below, two
  crossed stripe patterns drawn apart and back together by pattern clips.
- **Pointillism:** a landscape painted region by region, each region's dots fading in large and
  settling. A pattern is a mask painted in its tint, so each colour of dots is a pattern of its own;
  one white-tinted pattern of coloured dots painted white on white.
- **Art Deco:** a sunburst turning a little each way, gold lines drawn out from the middle, fans
  opening, the title shining.
- **Kinetic Mobile:** three hanging arms, each turning about where it hangs (the middle of its
  box), swinging and dying away a beat behind the one before.
- **Constructivism:** a red band and a black band slam in from opposite sides, then a circle is
  stamped and a word pushed in at an angle. The bands are drawn diagonal in their pictures, so a
  move does not undo a turn.

The four collections share one exporter: `scripts/showcaseCollections.js` says where each panel
goes and what its file holds, and `scripts/export-showcases.mjs [collection…] [--check]` writes or
checks them. The films' and songs' scripts are that exporter for one collection, kept by their names.

Verified locally:
- `test/showcaseCollections.test.js` (new):
  - The files are the scripts', and every clip, marker and script survives the file.
  - The gears turn alternately at their teeth ratios on the knob's value.
  - The reels turn a third of a turn a beat.
  - The domino script answers each marker by playing a scene the panel has, round and round.
  - The clock script, run at 22:15:30, holds the hands at the half minute, 15.5 minutes and 10.26
    hours, and asks to run again in a second.
  - Every pattern clip moves a pattern its control has.
- Each panel recorded frame by frame in Chromium, its frames checked by eye:
  - the gears following a hand on the knob;
  - the reels on a running transport;
  - the domino chain going round through its markers and the real script;
  - the clock at the page's time, its second hand ticking.

## As built: the showcases in the editor (2026-11-26)

The owner asked for the showcases to work in the editor itself, not only in the recordings. Each of
the 49 was opened as File > Open opens a `.cepanel` and played in the editor's Preview. 48 played
with no page, console or script error; Domino Run did not. Three things changed:

- **They are installed.** The CMake install and the Windows installer took only `Control set
  starters` from `CE/panels`, so an installed CEditor had none of the four folders. Both now
  install all four; `test/showcaseInstall.test.js` holds both lists to `showcaseCollections.js`.
- **A marker whose scripts are paused says so.** A panel opened from a file runs no code until it
  is trusted (the trust banner). Domino Run's first marker therefore found no action and said "no
  script defines that action", which sent people looking for a script that was there. When the
  panel's scripts are waiting for that approval, the marker now says it once, as a warning: the
  scripts are paused, and "Enable scripts for this session" will let it call its action.
- **Domino Run starts its own run.** Enabling scripts restarts the scripts, not the scenes. The
  opening run had passed its marker before the script could answer it, and the dominoes lay where
  they fell. The script now plays the run as it starts, which does nothing while no Preview is
  live (`animatePlay` returns false).

The user manual's Animation Designer section now says where the showcases are and which wait for
the transport, the pointer, a knob or trusted scripts.

Not changed: the editor draws its grid over a panel's plain background in Preview when the grid is
on. That is the view setting, and the exported plug-in and the player never draw it.

Verified locally:
- The browser check `showcases` (new) opens panels as File > Open does, in the real editor's
  Preview. One film, song, mechanism and gallery panel each play with no error, and:
  - the pointer moves Every Breath You Take's eyes;
  - Blue Monday plays only while the transport runs;
  - a drag on Gear Train's knob turns the gears;
  - Domino Run waits behind the banner, its marker warning once and logging no error; once
    enabled, the dominoes' marker plays the ball and the ball's the bell;
  - Clockwork's hands are held at the time of day once its script is enabled.
- `test/showcaseCollections.test.js`: the domino script starts a run as it starts.

## As built: the Animated Synths, and a note let go (2026-11-26)

The owner asked for panels for real synths that use animation where it suits the instrument, one
from each of Moog, Roland, Yamaha and Korg, with a mockup first. The mockups were approved with the
additions they proposed. Three panels are built (`scripts/synthPanels.js`, written to
`CE/panels/Animated Synths/` by `export-showcases.mjs`); the Yamaha reface DX waits for its manual's
chart of the twelve algorithms, which this environment cannot reach and which is not drawn from
memory. (It was later reached, and has no such chart: see the YC61 below.)

Every knob and slider is bound to a parameter of the instrument's profile as the editor binds a
dropped one: the binding, then the parameter's range and choices adopted (`parameterAdoptionPatches`),
and the panel names the profile in `requiredProfiles`. A knob on a choice starts on the profile's
own choice; the rest start on a patch worth looking at, sent nowhere until touched. What is drawn is
what the profile knows, and where the mockups went further than that they were cut back:

- **Moog Subsequent 37: the signal path.** Each mixer line glows with its channel's level (a scene
  on each level's value); the filter's picture, three widths wide and shown a width at a time,
  slides with CUTOFF while its resonant peak fades with RESONANCE (two scenes on one picture: the
  image inside its clip, and the control's opacity); each note sends a pulse from the bus through
  the ladder and the VCA to the output; a lamp is lit while a note is held. The mockup's envelopes
  redrawing as their stages turn is not built: the Envelope control redraws from stage values only
  when linked to a custom component's channels, not to knobs, and a scene cannot bend a line.
- **Roland JU-06A: time.** The keys from C3 to C5 light while their notes are held. Each note's
  echoes step out one after another, as many as FEEDBACK leaves, as far apart as TIME sets and as
  loud as LEVEL (three scenes on each echo, moving its place, its opacity and its flash). The
  chorus shimmers behind its knob as far as CHORUS is turned, and a lamp marks the transport's
  beat. The mockup had the chorus showing positions I, II and I+II and the LFO lamp blinking while
  TEMPO SYNC was on: the profile says a JU-06A switch "is a number until the instrument shows where
  its positions fall", so the panel shows the number's size, and the lamp is labelled as the beat.
  The echoes keep their own step: the delay's real time is not something a scene can follow.
- **Korg minilogue xd: the screen.** The scope shows VCO 1's wave, square, triangle or saw, as
  its WAVE knob says. A touched control's name is pushed onto the screen and its value written
  under it (a choice by its label); a program change rolls its number in, counted as the profile's
  banks count (bank select LSB times 100, plus one); the step lamps walk a bar of sixteen, four a
  beat, a sixteenth apart at the tempo the beat came at. The mockup's scope bent the wave with
  SHAPE; the profile says nothing of what SHAPE does to each wave, so the scope does not guess.
  The screen is a panel script: a script answers one event (its Runs on setting), so the three it
  needs are `on('*', …)` listeners set up as it loads. The first version defined `onControlChanged`
  and the rest as functions, and nothing called them.

**A note let go.** A MIDI trigger's message can now be `noteOff`: a note's release, or a note-on at
velocity 0, as MIDI says. The Designer offers it as "A note let go", and the scene list says "Note
C4 let go". A key lit by one scene and darkened by another needs two more things of the runtime,
and both are general:

- **Scenes draw in the order they last started** (`sceneRuntime.js`). Every scene that has played
  stays drawn, held at its end, and where two move the same thing the later in `plays()` wins. That
  order was the panel's scene list, so a "let go" scene listed after its "note" won for good and a
  key lit once never lit again. It is now the order they last started: a trigger, a script's play
  or seek, an effect; a scene a hand drives starts each time the hand moves it, and until then lies
  under the rest. A looping scene going round keeps its place. (That alone held a loop still under a
  pop that had ended; a scene that has played out now draws under the rest: see the YC61, below.)
- **A later scene takes a property over** (`mergeKeyframeOutputs`). With the order right, a key
  still lit up again when another key was struck: Chromium stopped putting the later of two held
  animations of the key's colour on top once a third key, sharing their keyframes, started its own,
  with the two animations, their order and their times all unchanged. So where a scene moves a
  property of an element, an earlier scene's animation of nothing but properties it moves there is
  left out rather than stacked under it. A scene's clips hold their frames before they start and
  after they end, so the later one decides those properties at every moment anyway: nothing drawn
  changes, and nothing rests on the engine's stacking. `sceneControlOutput` now says what each
  animation moves, element by element. The control's own animations are kept as they were.

The panels' section frames are drawn: a control set dresses a Label's own border its way, and in
the sets these panels use it drew none.

Verified locally:
- `test/synthPanels.test.js` (new): every bound control binds a parameter its profile has, by the
  profile's role, on the port its control prefers, with the range or choices adopted and a choice
  starting on the profile's own; every value clock is driven by a bound control; the Moog's lines
  follow their own levels and its filter picture takes two scenes on two properties; each of the
  JU-06A's 25 keys is lit by its note and let go by its release, back to its rest colour; each echo
  takes three scenes on three properties; the minilogue's script pushes a new name in once, writes
  each value, names a choice by its label, counts programs by bank and walks four steps a beat at
  the beat's tempo.
- `test/sceneRuntime.test.js`: scenes in the order they last started, a looping one keeping its
  place, a seek starting one too; a hand-driven scene under the rest until moved.
- `test/sceneModel.test.js`: a later scene takes over a colour from an earlier one in either order,
  keeps the control's own, and leaves an earlier move its place when only its fade is taken.
- `test/sceneMidi.test.js`: a release heard by its own trigger and not by a note's.
- The browser check `showcases`: a JU-06A key lit while held, back when let go and still back when
  another note comes; a Moog note sends its pulse and its lamp; the minilogue's screen, once its
  scripts are enabled, names VCO 1's WAVE and its choice, its scope showing that wave, and rolls a
  program's number in.

## As built: the Yamaha YC61, and a drawing on a still control (2026-11-26)

**Why not the reface DX.** With Yamaha's site reachable, the reface DX's manuals were read: both
editions of the Owner's Manual, the Reference Manual and the Data List. None charts the twelve
algorithms; the Owner's Manual draws algorithm 8 as an example of the ALGO screen, and that is all.
A community note on GitHub says seven are the DX9's, three the DX7's 13, 25 and 30, and two custom,
but not which number is which. With the owner's agreement the fourth panel is the **YC61** instead,
whose profile carries what an animation needs.

**What the manual gives, and what follows from it.** The Owner's Manual prints each rotary speed's
range and default: horn fast 209.4 - 817.6 rpm, default 413.8; drum fast 189.3 - 736.8, 373.5; horn
slow 23.0 - 89.6, 45.4; drum slow 22.7 - 88.3, 44.8. Every default is its range's geometric middle to
the printed 0.1 rpm, so a value v (1 - 127, default 64) is low x (high / low) ^ ((v - 1) / 126) rpm.
The ramps are printed as factors, 0.21 - 1.00 - 2.00 for 14 - 64 - 127, with defaults 1.30 (horn, 83)
and 1.00 (drum, 64): (v - 1) / 63 meets all four. What a factor of 1.00 takes is not printed; the
panel's script uses 1.2 s and says so. The drawbars' table (0; 1 - 18; 19 - 36; ... 127) gives the
steps 0 - 8.

**The panel** (`scripts/synthPanels.js`, `Yamaha YC61.cepanel`):
- Every control bound to the YC61 profile: the upper manual's nine drawbars (pulled down for more),
  vibrato/chorus, percussion, the rotary speaker's SLOW/FAST and ROTATION, and its eight speed and
  ramp knobs. Its switches are radio groups that report each change (`emitValueChange`; a group says
  nothing unless asked) in the segmented style, so a choice's label has room.
- **The rotary speaker, turned as the YC61 turns it.** A panel script keeps each rotor's speed and
  angle: the speed eases toward the one SLOW/FAST and ROTATION ask for, at the rotor's own
  acceleration or deceleration factor; the angle is the speed run on. Each rotor has a scene the
  script holds at its angle (`animateSeek` 25 times a second) and one it holds at its speed, which
  fades the rotor into a blur past 100 rpm: at 400 rpm a drawing a frame cannot show it turning.
  The readouts give the rpm.
- **The organ's wave**, drawn by a script attached to the screen (`event: 'onDraw'`, `target:
  'Wave'`): each footage a sine at its pitch (16' an octave down, 5⅓' a fifth up ...), as loud as its
  drawbar's step in eighths, each faint and their sum bright, with the registration under them. The
  loudness of a step is the panel's (the manual gives no level law), and is said on the panel.
- The 61 keys are drawn and do not light; the JU-06A already shows keys held.

**A drawing on a still control never showed.** Preview folds the controls nothing moves into one
picture baked from the document (the still ground), and a control a script writes to is taken out of
it (`stores/scriptTouchedControls.js`). A drawing is not a write: it lives only in the script's own
store, so a script drawing on a folded Label or Background had its commands recorded, published and
painted onto a control that was not on screen. The drawing API's own description names the case
("a scope trace over a Background"). Every drawing command now takes its control out of the ground,
as a write does; `sceneryScripts.test.js` holds it.

**A lamp that stopped blinking after a hover.** CI's browser checks failed on the commit before
this one, at `scenePlayback`'s hover, and so did a local run of all fifty. The lamp there blinks in a
loop from the panel's opening, and the pointer over the knob plays a Glow on it, a pop of its scale
and opacity. The Glow started later, so it was on top, and the Blink's fade, moving nothing the Glow
does not, was left out under it, as a later scene's take-over says. Right while the Glow ran; but
the Glow then held its last frame, still the later of the two, so the Blink stayed left out and the
lamp never blinked again. The check asked for both animations running during the hover, which the
take-over had made wrong as well.

A scene that has played to its end now draws under every scene still going or held where a seek or
a hand put it; within each, the one started last is on top, as before. A first cut put every
stopped scene under the running ones, and `scenePlayback` caught that too: a script holding the roll
on a knob form's readout with a seek, while the words it rolls were still typing in, saw the typing
on top. A seek is a script holding a scene where it wants it, and a hand-driven scene once moved is
where the hand put it; neither is a leftover. A hand-driven scene never moved still lies under all.

Also found on the way, both about scripts rather than the editor: a script answers one event, so one
that draws needs its event and target (`f.script` takes them now); and a control is painted only
when a script asks (`drawRedraw`), so the wave's script asks as it starts.

Verified locally:
- `test/synthPanels.test.js`: the speeds at 1, 64 and 127 against the printed ends and defaults, the
  factors at 14, 64, 83 and 127, the drawbar table; the rotary script, on a clock of its own, starting
  at 45 rpm, the horn ahead of the drum a second into FAST, both settling at 413.8 and 373.5 rpm and
  blurred, and ROTATION off braking to 0; the wave script asking to be painted, drawing one line a
  sounding footage and their sum, the registration 88 7040 002, and redrawing for a drawbar alone.
- `test/sceneryScripts.test.js`: a label drawn on leaves the ground, and only it.
- `test/sceneRuntime.test.js`: a loop on top again once a pop on it has played out, and staying
  there as it goes round; a scene a script seeks drawing over one still playing, and under it only
  once both have played out and the other started last; a hand-driven scene under one played out
  until moved, then over it, and under it again only while it plays.
- The browser check `scenePlayback`: the Glow plays over the Blink while the pointer is over the
  knob, and once it has ended the Blink is on top again, running, the Glow under it, held.
- The browser check `showcases`: the YC61 turns at 45 rpm, FAST ramps the horn up toward 413.8, and
  the wave shows on its screen.
- Recorded in the editor's Preview in real time (its rotors run on the script's timers): SLOW, FAST
  and back, three drawbars moved, ROTATION off.

## As built: Components, the Knob first (2026-11-26)

The owner's Components showcase: each kind of control's own animation presets, in the library under
its name and on panels of their own (`CE/panels/Components/Knob/`). The decisions, the catalogue
and what the engine needed are in [component-presets.md](component-presets.md). In short, for this
record: a preset may now carry a state's rule; a knob's readout takes its part's keyframes and
transitions; a knob's plates take their part's scale and keyframes as a whole, about the dial's
centre; a preset's transition named as one of the control's own, easing the same things on the same
change, takes its place; a name ↔ value swap plays when the words become the value, not on each new
value; and a third built-in scene preset, Knobs wave.

## As built: Components, the Knob's second half (2026-11-26)

Ten more knob presets, and what the engine learned for them, recorded in full in
[component-presets.md](component-presets.md). For this record: a keyframe trigger **on each step of
the value** (`valueStep`), which knows which way the value turned, and a text effect's direction can
be that way (`turn`); a sixth kind, **Words** (`emit`), that throws the value or the change out of a
knob's dial; three text effects, **Odometer**, **Fly** and **Fan**, the last two moving a scale's
marks about the dial's centre; a readout that sits in the cap; two effects on the same marks taking
turns rather than hiding each other (the first half's Countdown never showed its ticks leaving); and
a value effect's clock that always moves (one could stop on its first frame).

## As built: Components, the Slider (2026-11-26)

The second component, recorded in full in [component-presets.md](component-presets.md): 49 presets
in the Knob's groups, read for a fader, and eight panels. For this record: a fader cap's
`Layout.lift`, drawn as a scale about its centre (a slider's own states patch its pointer's
`Layout.scale`, which no renderer drew, and drawing that would have enlarged every slider); a
vertical slider's readout clear of its cap; words thrown and ticks flying and unfolding on a line;
and a gesture that plays a value effect or words, which the Animation tab offered and never played.

## As built: Components, the Button, phase 1 (2026-11-26)

The third component, in [component-presets.md](component-presets.md): 18 presets that move the
whole button, in three groups, and four panels. For this record: a preset's state used to keep every
value the control already set, the type's own included, so Sink and the Animation tab's Press squish
pressed every button to the 0.985 its type gives it; a value still at what the type made is now
nobody's choice and gives way (`authorsStateValue.js`).

Phase 2, the same day: a device key's own parts play keyframes, colour frames and eased state
changes, its legend plays text effects and its caption the control's own (ButtonDeviceParts and
ControlAnatomy, given what CanvasControl plays); a preset on a part the button's set does not draw
is refused, judged as drawn. 23 presets on the lamp, the key, the legend and the caption, four
panels, and Chase in Together.

And what that left, on 2026-11-27: thrown words say words of their own or a count, and a button
throws them, rising from its key (drawn by CanvasControl beside the content); and a keyframe
animation can play on `hold`, over exactly a timed button's own hold time, stopping if it is let go
early. 11 presets, two panels.

## Corrected: the wipe, and a toggle made to start on (2026-11-27)

Both found recording the Button showcase in Preview for the owner, who said to fix them.

**The wipe never wiped.** Since step 2 its keyframes ran from `clip-path: inset(…)` to nothing, the
words' own `clip-path: none`, and CSS cannot blend an inset() with `none`: it holds the first and
jumps to the second halfway. So every wipe — the text effect, the Wipe swap of a scene, the Button's
Wipe preset — hid the words for half its time and then showed them whole. Measured in Chromium and
in WebKitGTK 2.52 alike: closed at 490 ms of 1000, `none` at 510. Both ends are now an inset(), shut
on one side and open on the rest, and blend in both engines; open stands 1em outside the words' box
(and shut 1em past the far side), so a glow round the letters is not cut off as they are wiped. An
in fills backwards only, so once a wipe is over the words have no clip at all.

**A toggle made to start on stayed off.** In Preview a click asked whether the toggle was "on, or
made to start on", which a toggle made to start on always is, so the first click switched it off and
every one after switched it off again; an LCD reading its On/Off said On throughout. The session
starts at the default and keeps what has happened since, which is what the drawing already read:
both now ask the session (`previewSwitchOn`, `stores/interactionPreview.js`), and the default only
before there is one. Breathe while on and Key lights, the showcase's two, switch off and on again.

Verified locally: `test/textEffects.test.js` holds both ends of every wipe, eight ways, an inset();
`test/interactionPreview.test.js` clicks a toggle that starts on and one that starts off four times
each, before and after Preview made their sessions. Both fail on the code as it was. Seen in Preview:
the Words panel's Wipe reveals its caption a letter at a time, and Breathe while on goes off and on.

## As built: the Showpieces (2026-12-02)

The owner asked for animations that show what the editor can do, without holding back. Two panels,
each an instrument that uses most of the engines at once (`scripts/showpiecePanels.js`, written to
`CE/panels/Showpieces/` by `export-showcases.mjs`; `test/showpieces.test.js`):

- **Reactor.** A scene on the Core knob's value is the panel: rings that turn faster and hot rings
  over cold ones as it rises, the heart from blue to white-hot, CRITICAL past 80%. The boot's last
  marker calls the script, which moves the core with `ce.anim.to`, so the value, and the scene with
  it, moves by itself. IGNITE is a hold-to-confirm key whose Executed state starts a scene of
  shockwaves, a flash and a shudder that reaches each control in turn by its distance from the core;
  its markers have the script take the core to the edge and back. SCRAM does the same downwards.
  Built-in presets on every control: numbers thrown off the core, detents, odometers, a lamp that
  fills over the hold, an alarm, meter ballistics; a hover loop that finishes its round and a pop
  that carries on from where it is.
- **Night Drive.** A scene whose playhead is a drag on the road, released to carry on: pulled, the
  dashes, the grid's cross-lines, the posts and the palms come down the road; flicked, it coasts to
  a stop. Each of those is one clip over the whole scene whose frames are worked out from its depth
  (`approach`: depth falls evenly with the road, drawn `F / z` below the horizon at `1 / z` of its
  size, a thing standing at the side scaled about its middle, which comes down less than its feet),
  a pass at a time, jumping back to the horizon in a ten-thousandth of the scene under the
  dashboard. Along the same scene the sun sinks behind the hills, night falls, the moon and stars come
  out, shooting stars cross and the city rises. Fifty markers along it call the script, which turns
  how soon each follows the last into a speed for the speedometer (the meter's own ballistics carry
  the needle, and a timer drops it when they stop coming) and a distance and a time of day for the
  trip computer. The pointer across the sky is the playhead of the hills' parallax, on a spring,
  seeked to the middle by the script until the pointer arrives; the LIGHTS switch's value is the
  playhead of the headlights catching and flickering on; a script watching the TUNE knob names the
  station.

Found filming them, and changed here:

- **A driven scene was read again from scratch on every frame it moved.** Each frame a hand or a
  clock moves a scene, every control on it asks again what the scene draws on it
  (`CanvasControl` → `sceneControlOutput`), and each clip's frames were copied, cleaned, hashed and
  written into `@keyframes` every time, though only where the clips are posed changes. Dragging the
  Night Drive's road (about forty clips of up to a hundred frames) ran at 13 frames a second, the
  pointer over its sky at 14 (headless Chromium, software rendering, 1600 by 1000, the panel at 70%).
  Now a clip is read once, by its object (`sceneModel.js` `readClip`; a clip is never changed in
  place, the editors write new ones), a scene's clips are sorted onto their controls once, and a
  read entry's frame hash is kept with its frames (`keyframeAnimation.js` `hashOf`): 23 and 38.
- **And each move was published twice.** `input` published the scene's new place to every control
  and then woke a frame that published it again. The frame alone does it now, before the next paint
  (`sceneRuntime.js`; `sceneClock.test.js` holds it): dragging the road, 30 to 35 frames a second,
  60 at rest.

Found building them, and not changed here:

- **A meter a set draws as a device keeps the device's proportions.** In Carbon Pro (and the other
  sets whose meter is a housing and a bar), a meter 54 by 300 drew as a small horizontal strip in the
  middle of its box: the anatomy is fitted into the box whole. Laying its parts out upright did not
  help, for the same reason. A plain meter (Graphite) fills its box, so the Reactor's columns are
  drawn in Graphite, with presets that fit it.
- **`ce.anim.to` on a Meter moves nothing you can see.** It moves the control's value, and a meter
  shows `Meter.value` (or what is routed to it). `ce.components.meter.value` does move it, and the
  Night Drive uses that.
- **Two engines, one element.** Every control is played by one scene only, or by scenes that move
  different properties of it and never at once; whether two scenes moving the same control's
  translate at the same time compose was not tried.

- **Flicking for a film.** A release carries on at the speed of the last 100 ms of movement
  (`gestureEvents.js`). Playwright's own moves reach a page this heavy 100 ms and more apart here, so
  a scripted flick measures nothing and the road stops dead; a person's pointer reports every 8 to
  16 ms. The films send their flicks through CDP's `Input.dispatchMouseEvent` with the event times a
  hand's would have.

What still holds them below sixty frames a second, above all in WebKitGTK, is measured in [the
performance record](animation-performance.md), each cause as a repair item.

Verified: Preview in Chromium, driven by the mouse (the Reactor through boot, a turn to CRITICAL and
back, the hold and SCRAM; the Night Drive from sunset to "00:00 ARRIVED" at 20.0 km in about ten
flicks, the lights on at dusk and the radio retuned), filmed, with no page errors.

## As built: Deep Zoom (2026-12-03)

The owner asked for two more Showpieces that push the editor to its limit, and for what it could not
do to be written down for repair. The first is **Deep Zoom** (`showpiecePanels.js` `deepZoom`,
`CE/panels/Showpieces/Deep Zoom.cepanel`, `test/showpieces.test.js`): the mouse wheel dives a
million times closer, through a galaxy, a star and its planets, a world at night, a city, a room, the
synth on its desk and, on the synth's OUTPUT socket, one knob. Turn the knob, and each world lights
in turn from the synth outward; scroll beside it, and you rise back through them, lit.

- **The dive is one scene on the wheel** (a wheel clock on a surface the size of the panel, 48
  notches from top to bottom, followed smoothly). Each world is a picture the size of the panel, and
  each has a clip over the whole scene that scales it ten times a decade about the middle, from a
  hundredth to ten times, with a roll of seven degrees a world, and hides it outside its three decades
  (`diveFrames`). Each world is drawn so that the next is exactly its middle tenth: the galaxy's star
  at the middle, the star's orbit through it, the planet's city, the city's lit skylight, the room's
  synth, the synth's socket. So the worlds hand over without a seam.
- **The knob is a point of the synth world** that grows with it to 300 pixels at the bottom, right
  of the middle (why: the third item below), and upright when it arrives. A second scene, on its
  value, lights the worlds one after another, the synth's LEDs first and the galaxy's knots last.
  Each world's lights are a pattern over its picture, and a scene moves a pattern's opacity at a place
  of its own (`Patterns.<name>`), so the dive and the answer never move the same thing.
- **The words follow the wheel both ways**: each world's name (a text effect a world, played by the
  wheel and so backwards on the way up) and its magnification, faded in and out by the dive; a depth
  gauge fills as you go. The script names, on an LCD under the knob, the furthest world it reaches
  ("CITY ANSWERS" … "ALL OF IT").

Found building it, and changed here:

- **A value clip let go of the value at its very end.** `sceneDrawnValue` read a clip as over at its
  end, so a scene a gesture holds at its end (a wheel turned all the way, a knob at its top) handed
  the value back: the depth gauge emptied exactly at the bottom of the dive. In a scene a gesture
  drives (`sceneRuntime.js` marks its play `driven`) a clip now draws its last frame there. Every
  other play still hands back at the end. A first try made that the rule for every play posed at an
  end, and the browser checks caught it: a scene that has run out, or that a script holds at its end,
  stays posed there, a preset's last frame is the value itself, and drawn as a frame it covered a
  meter's own needle animation (`scenePlayback`). `valueDrawn.test.js` holds both.
- **The Showpieces turn the panel's grid off**, as the Components panels do (the seventh item below).

Found building it, and not changed here, for repair. Each says how to see it again.

1. *Repaired, 2026-12-03 ([below](#repaired-the-items-the-showpieces-found-2026-12-03)).* **A scene stretches, without a word, to its longest clip** (`sceneFormat.js`, the scene's length is
   the larger of its own and its clips' span). For a scene a gesture drives that moves where
   everything lands, since the clock runs over the stretched length. A 350 ms text effect on the last
   name, starting 300 ms before the dive's end, made the dive 6,050 ms long; the wheel's last notch
   then posed every clip 50 ms past its end, which is how the gauge kept emptying after the fix
   above. *To see it:* a 1,000 ms scene on a knob's value with a clip from 900 ms for 300 ms saves as
   1,200 ms, and the knob at its top poses 1,200. *Repair:* the Designer shows a scene stretched by a
   clip (or refuses a clip past the end of a scene a gesture drives), or a clock maps onto the length
   the scene was given. `showpieces.test.js` holds the dive at its length.
2. *Repaired, 2026-12-03.* **A value clip lets go of the value after its end.** By design, for a scene that plays and ends;
   for a scene a gesture drives that is a clip shorter than the scene going blank past its end, where
   a Transform clip holds its last frame. Not met here once the clips filled the dive, but the two
   kinds of clip disagree. *Repair:* decide whether a value clip in a scene a gesture drives holds
   like the rest.
3. *Repaired, 2026-12-03.* **The wheel reaches only the control under the pointer.** Preview hands the wheel to the control
   the event lands on (`PanelPreviewSurface` `sceneInput`), and a control under it never hears it. A
   knob on the wheel surface takes the wheel over itself (its Wheel switch is on by default, and with
   it off nothing hands the wheel on to what is under it). So the Deep Zoom's knob sits right of the middle, never over
   it, and its hint says to scroll beside it. *To see it:* the wheel over the knob at the bottom turns
   the knob instead of rising. *Repair:* a scene clock on the panel itself, or a control that lets what
   it does not use (the wheel, a press) through to what is under it.
4. *Repaired, 2026-12-03.* **A marker fires only going forward** (`sceneRuntime.js`, a clock's markers). Rising back up the
   dive, the script hears nothing, so it cannot say which world you are in. The names and
   magnifications are therefore fourteen labels the scene fades, not two the script rewrites, and
   the script hears only the bottom. *Repair:* a marker that fires going back as well, telling its
   action which way.
5. *Repaired, 2026-12-03.* **A transform's scale stops at ten** (`FRAME_LIMITS`). A million times is six decades, so each
   world is its own clip. That suits this panel (the clip a world is also what fades it), but nothing
   can be zoomed past ten times by one clip. *Repair, if wanted:* a higher limit; it guards against a
   slip of the keyboard, and a hundred still would.
6. *Repaired, 2026-12-03.* **A pattern's source refuses `(`, `)` and `'`** (`patternLayers.js`, `DATA_IMAGE`), which
   `encodeURIComponent` leaves as they are, so an SVG tile with `rgba(…)` or `url(#…)` encoded the
   usual way is not drawn, and nothing says so. A picture fill takes the same text and draws it. The
   refusal guards the `url("…")` the source goes into. *Repair:* percent-encode the three on the way in
   (in a data URL they mean the same), or say in the inspector that the source was refused. The Deep
   Zoom's tiles escape them (`tile`).
7. *Repaired, 2026-12-03.* **The panel's grid is drawn in Preview and in the exported player**, and is on for a new panel
   (`panelDefaults.js` `gridEnabled: true`; `EditorCanvas` hands the grid to `PanelPreviewSurface`;
   `Player.svelte` draws it too). Behind the Deep Zoom's space it turned the dark into graph paper. An
   owner's call: the grid as an aid to editing, which Preview and the player leave out, or as part of
   the panel's look, off for a new panel and apart from snapping.

What it costs to draw is in [the performance record](animation-performance.md) (item 9: each new
scale of a picture is rasterised again; the dive 36 to 40 frames a second in Chromium, 9 to 10 in
WebKitGTK).

Verified: Preview in Chromium, driven by the mouse (the wheel 48 notches down, the knob turned to "ALL
OF IT", the wheel back up to the galaxy, lit), filmed, with no page errors; WebKitGTK through
xdotool, measured, the gauge full at the bottom in both.

## As built: Fluidly, a hand that travels (2026-12-03)

The owner, after the Deep Zoom and the Night Drive: zooming with the wheel and driving with a drag
"feels very unnatural, makes it slow down every time". It did, and measurably. Both clocks followed
**smoothly**, which closes 63 % of the gap to where the hand put the scene in 90 ms: fast at once,
then slower and slower. Each notch is a new gap, so a hand turning the wheel steadily, a notch every
200 ms, moved the dive in surges and brakes five times a second (in `sceneClock.js` itself, from 11.5
notches a second down to 1.4 and back; in Chromium, 0.12 to 0.94 worlds a second between the tenth
and ninetieth percentile, under a hand averaging about half a world a second). The road was worse: a flick carried on with
its speed for only 300 ms, and the next press stopped what was still moving dead, so every flick was
a jolt, a short glide and a stop.

**A fourth follow, `fluid` ("Fluidly")**, for a scene a hand travels through a notch or a flick at a
time (`sceneClock.js`, `FLUID_*`):

- **Critically damped** toward the target (`FLUID_OMEGA` 7 a second), solved exactly over each frame.
  The speed never jumps, so a new notch does not start a surge: it bends a speed that is already
  there. Critical damping never passes the target, so a dive stops where the wheel put it, with
  nothing to spring back from.
- **A drag let go carries on for 900 ms** (to 37 %), not 300.
- **A press keeps what is still moving**, braking it (to 37 % in 250 ms) while the hand is on it. A
  quick flick keeps most of the speed and adds its own on release. A hand held still stops the road
  as a hand would.
- **Reduced motion is unchanged**: the scene follows the hand exactly and does not carry on.

What it costs is lag: under a steady hand the scene runs about two-sevenths of a second behind it,
and it comes to rest half a second to 0.7 s after the last notch (within an eighth of a notch;
smoothly, a quarter of a second). For a hand travelling, that is the glide wanted. For a scene that
must stay under the finger, such as a cover dragged open, `smooth` or `exact` still fits, so `fluid`
is offered beside them, not in their place.

Measured in Chromium (`fluid/feel.mjs` in the session's scratch, production-mode server, the Deep
Zoom with its Dive set to each follow; speeds in worlds a second, eight notches a world, over 50 ms):

| Wheel | Follow | 10th pct | median | 90th pct | Within 1/8 notch after the last |
| --- | --- | --- | --- | --- | --- |
| a notch / 200 ms | smooth | 0.12 | 0.38 | 0.94 | 249 ms |
| a notch / 200 ms | fluid | 0.38 | 0.48 | 0.54 | 554 ms |
| a notch / 120 ms | smooth | 0.28 | 0.66 | 1.22 | 227 ms |
| a notch / 120 ms | fluid | 0.60 | 0.72 | 0.78 | 697 ms |

The frame rate did not move (52 to 55 a second either way): following a target costs nothing next to
drawing the worlds.

**The Showpieces use it.** The Deep Zoom's Dive and the Night Drive's Journey follow fluidly. The
road is longer, 4,000 pixels to the city instead of 3,000: fluidly, a flick (120 pixels in 150 ms)
went a quarter of the way instead of an eighth, and a road over in four flicks is not a journey. At
4,000 a flick is a fifth of it, and flicked steadily, every half second, the road holds its speed
within about 10 % (smoothly it swung by three-quarters).

Found doing it, for repair:

8. *Repaired, 2026-12-03.* **A clock's span stops at 4,000** (`cleanClock`, pixels for a drag and notches for the wheel
   alike). The Night Drive wanted a longer road than that allows. A guard against a slip of the
   keyboard; 4,000 notches is absurd, 4,000 pixels is about four screens. *Repair, if wanted:* a
   higher limit for a drag.

`sceneClock.test.js` holds it: the steady wheel's speed within a third under `fluid` and swinging more
than fivefold under `smooth`, the rest exactly at the target and never past it, the throw that goes
further and adds, the hold that brakes, and reduced motion.

## As built: Storm (2026-12-03)

The second of the two Showpieces that push the editor to its limit, and the one that pushes it
widest: **Storm** (`showpiecePanels.js` `stormPanel`, `CE/panels/Showpieces/Storm.cepanel`,
`test/showpieces.test.js`). A coast at night, and you are the weather. The RAIN fader runs from a clear
night to a downpour of 300 drops; the pointer's speed across the sky is the wind, which leans the
rain, bends the pines and drives the clouds and the waves; a click on the sky strikes lightning there,
the panel lights up and shakes, and the thunder comes as late as the strike is far. A barometer, a rain
gauge, a wind meter and a screen read the storm, and it rolls in by itself as the panel opens. Where
the other Showpieces move a few dozen controls a lot, this one moves about 380 a little: what it
measures is what a control costs.

- **The rain is 300 Labels in eight sheets.** Each drop is a gradient streak with one clip, the whole
  of a looping scene, that drops it through its sheet a few times a loop and jumps it back to the top
  where it cannot be seen (`fallFrames`), each at a phase of its own (the kit's `seeded` random, so the
  panel is the same every time it is built). A sheet is a Container a size larger than the view, so
  that leaning eighteen degrees either way it still covers it.
- **The storm is one scene on the fader's value** (`Weather`, followed smoothly): the clouds come over
  and light up from below, the sky and the sea darken, the crests and the mist come up, and the eight
  sheets come in one after another, the first while it is still a drizzle.
- **The wind is the WIND knob's value, which is another scene's playhead** (`Gust`): the sheets lean
  from eighteen degrees one way to eighteen the other, the pines with them. The script turns the
  pointer's speed over the sky into the knob's value with `ce.anim.to`, settles it back to the storm's
  own 700 ms after the last sweep, and runs the clouds' and the crests' patterns with it (a pattern's
  speed and direction, written only when they change by a step).
- **Lightning is three bolts and a scene each** (`Strike1` to `Strike3`, 700 ms): the script moves the
  next bolt under the click, plays its scene (the bolt, a flash over the panel, the clouds lit from
  inside, a shake), and plays `Thunder` 600 ms later for every kilometre away the strike is, at
  random from 0.4 to 4. Above seven tenths of rain it strikes by itself now and then.
- **The instruments are written only when what they show changes** (`show` in the script): a write is
  a change to the panel, and the fader moving sixty times a second need not be sixty of them.

Found building it, and changed here:

- **Every control was worked out again whenever any control was written.** The preview surface works
  out each control's props in its template (`previewPropsFor`), and that ran again for every control
  on every change to the panel, making new objects each time; each control then took all of it as new
  and resolved its control set again (`resolveControlForSet`, a copy of the control) because its
  spread props read the whole panel. One meter's reading cost 300 ms with Storm's 380 controls, three
  frames a second. Now the surface hands a control back the very props it had when nothing in them
  changed (`utils/keptIfSame.js`), works out the panel's set once rather than once a control, and each
  control keeps its resolved control per control object and set (`CanvasControl` `forSet`).
  `keptIfSame.test.js`.
- **Each control read the whole list of scenes playing**, so a strike starting anywhere re-worked every
  control's animations. A control now takes only the plays of scenes that move it
  (`sceneTouchesControl`), and keeps the same list while they do not change.
- **A looping scene restarted every animation in it every lap.** A lap flipped the scene's phase, the
  phase is in every animation's name, and a new name starts the animation again: 300 drops restarted at
  once every 2.4 s, a hitch each time, and drifted against the browser's clock between. A play now
  carries a `run` as well, which flips only when the scene is started. A clip that is the whole of a
  running loop (from nought, the scene's length, once, forwards, no delay) is written as one animation
  that loops by itself (`infinite`), named for the run, so a lap leaves it alone; a clip of part of a
  loop still plays once a lap. The laps are timed from the run's start, so a timer that fires late is
  made up on the next. `sceneModel.test.js`, `sceneRuntime.test.js`.
- **Three ways a control a scene or a script needs was folded into the still ground** (the printed
  matter of a panel is drawn as one picture, `sceneryModel.js`):
  - a control inside a Container that a scene animates (the drops in their sheets);
  - a Label whose value a scene's clock listens to (`sceneControlIds` now includes the clock's
    control). The other Showpieces' touch surfaces had been kept live only because something that
    moves was drawn under them;
  - a Label a script listens to by name for the pointer or a click (`addListener` notes it), which is
    what Storm's sky is: folded, it heard nothing. `sceneryScripts.test.js`.
- **A gradient stop written as `rgba()` drew the whole gradient as nothing.** The kit wrote the
  Showpieces' translucent stops that way; a stop is drawn as `#` and its text (`gradientCSS.js`), so it
  reached the page as `#rgba(…)`, and the Reactor's heat, the Night Drive's sun glow, city glow and two
  of its lines were never drawn. The kit now writes `#AARRGGBB` (`stopColour`), and
  `showpieces.test.js` holds every stop of every Showpiece to a colour the page can draw. The editor
  itself still accepts such a stop without a word (item 11).
- **`onPointerMove` was documented as heard only while a button is held.** It is heard whenever the
  pointer moves over the control, about 30 times a second; the manual now says so.
- **The Display panel's Colors tab scanned the whole document 80 ms after every change to the
  panel** (`DisplayPanel.svelte`, the document's colours), so a running script kept it scanning. In
  Preview it now waits a second.

Found building it, and not changed here, for repair (numbered on from the Fluidly section):

9. *Repaired, 2026-12-03, for what wakes; the written control's own cost left.* **A write to any control still wakes every control.** Each control is handed the panel's list
   of controls and reads its props through the surface's spread, so a write to one control (a meter's
   reading, the knob the wind turns) marks every control's reactions dirty, Svelte checks each of
   them, and the surface resolves each control's preview again (`resolveInteractiveControl`, a deep
   copy compared back to the old) before the props are found unchanged and kept. Under a hand on
   Storm's sky with no rain at all, 3.5 s of every 6 s was script, 3.2 of it that flush: about 23
   frames a second. Keeping the resolution itself is not safe as things stand: it reads more than
   the control and its session (another control's value for a label or a meter showing it, held
   peaks, thirty value sources). *To see it:* Storm at any number of drops, the pointer swept across
   the sky, against the same at rest. *Repair:* the [performance record's](animation-performance.md)
   item 2, which this is the rest of. Done there: a write to the WIND knob now visits 32,357
   reactions where it visited 43,357, 26,738 of them the knob's own and 620 the other seventy
   controls' together, and the hand on the sky draws 28 to 29 frames a second where it drew 21 to 23.
10. *Eased, 2026-12-03, by item 9's repair (rolling in, 32 to 34 frames a second); the design still open.* **A value a script moves is a write to the panel every frame.** `ce.anim.to` on a control's
    value writes the document each frame it runs, and so pays item 9 every frame: Storm rolling in
    by itself (the fader eased to 0.6 over eight seconds) draws 27 frames a second with no rain at
    all, where the same storm standing draws 60. *Repair:* with item 9; or a value a script
    animates drawn from the preview's session and written to the document once, where it settles.
11. *Repaired, 2026-12-03.* **The editor draws an `rgba()` gradient stop as nothing, and says nothing.** A stop is drawn as
    `#` and its text unless it is six or eight hex digits (`gradientCSS.js` `gradientStopCSS`), so a
    panel from a generator or another tool that writes `rgba()`, `hsl()` or a colour's name draws
    the gradient as nothing, in Preview and in the player. The colour picker and a script's `set()`
    write hex, so only a file meets it. *To see it:* a stop `rgba(255,0,0,0.5)` in a saved panel.
    *Repair:* read the CSS forms in `gradientStopCSS`, or turn them into `#AARRGGBB` when the panel
    is read.
12. *Repaired, 2026-12-03.* **A clip turns and scales a control only about its middle.** There is no origin to set
    (`keyframeAnimation.js` writes none, CSS's default is the middle). A pine that bends in the wind
    bends about its foot, so Storm draws each pine in the top half of a box twice its height
    (`PINE`), its foot at the box's middle. *To see it:* a clip that rotates a tall, thin control
    swings its foot as far as its top. *Repair:* an origin on a clip (or on the Transform section),
    in fractions of the box, as the frames' editor would show it.

What it costs to draw is in [the performance record](animation-performance.md#storm-2026-12-03): at
300 drops, 7 frames a second rolling in, 21 standing, 8 under a hand on the sky and 13 through the
strikes in Chromium (from 3, 12, 4 and 5 before the changes above).

Verified: Preview in Chromium, driven by the mouse (the storm rolling in, the wind swept both ways,
three strikes, the fader up to a downpour and down to a clear night), filmed, with no page errors;
WebKitGTK through xdotool at 50, 150, 300 and 500 drops; ten minutes of storm with a strike and a
sweep every five seconds.

## Repaired: the items the Showpieces found (2026-12-03)

Nine of the twelve items found building the Showpieces, numbered as above. Three owner's calls came
first: the grid is an aid to editing; a scale up to a hundred and a drag up to 20,000 pixels; a value
clip holds like the rest.

1. **A scene a gesture drives keeps the length it was given** (`sceneFormat.js` `cleanScene`). Its
   clock maps the hand onto that length, so a clip past the end is cut there (`fitClip`: started no
   later than 10 ms before the end, and no longer than what is left) rather than the scene moved
   under everything else. A scene that plays by itself still grows to its last clip, as before:
   nothing is mapped onto its length, and a clip cut short would be lost from a scene that plays it.
   Either way the Designer now says so as it happens (`sceneFits`: how far a scene was stretched,
   or which clips were cut). The case the item gives, a 1,000 ms scene on a knob's value with a clip
   from 900 ms for 300, keeps 1,000 with the clip cut to 100. `sceneClock.test.js` holds both kinds.
2. **A value clip holds past its end in a driven scene**, as a Transform clip does
   (`valueDrawn.js` `sceneDrawnValue`): when nothing on the value is playing, the clip that ended
   last draws its last frame. A scene that plays and ends still hands the value back, as decided at
   the time of the Deep Zoom. `valueDrawn.test.js`.
3. **The wheel goes through a control that does not use it** (`PanelPreviewSurface` `wheelThrough`).
   The control the wheel lands on now says whether it used it: took it as a value, a scroll or an
   edit, or has a script (`onWheel`, `scriptsHearOn`), an animation or a scene that hears it. One that
   used none of it hands the wheel to each control under the pointer in turn, down to the first that
   does, and the event stops there, so a container it sits in does not take it again. So a knob with
   its Wheel off, a label or a picture over the Deep Zoom's space lets the dive through; a knob with
   Wheel on keeps the wheel, as before. Held by `scenePlayback`: a notch over a Wheel-off knob moves
   the scene under it a quarter, over a Wheel-on knob not at all (and with the hand-on taken out, the
   first fails). A press is not handed on: the repair named it too, but nearly every control uses a
   press, and no Showpiece needed one through. The Deep Zoom is left as built: its knob turns by the
   wheel, by design.
4. **A marker can fire going back as well** (`sceneRuntime.js` `crossMarkers`). A marker with
   **Going back too** ticked (`back: true`, offered only on a scene a clock drives) is called as the
   hand takes the scene back past it, latest first, and every marker's action is handed which way:
   `run(action, { scene, direction })` with `"forward"` or `"back"` (`panelRuntime.js`
   `runMarkerAction`). The two ways are mirror images: forward, a marker is called as the scene
   reaches it; back, as the scene leaves it for somewhere before it. So a hand that rocks across a
   marker calls it once each way, and a marker at the very start, which nothing goes before, is
   never called going back. `sceneMarkers.test.js`.
5. **A transform's scale goes to a hundred** (`FRAME_LIMITS.scale`). Still a guard against a slip
   of the keyboard; two decades a clip.
6. **A pattern's source percent-encodes `(`, `)` and `'`** on the way into its `url("…")`
   (`patternLayers.js` `patternImageUrl`), where it used to refuse them; in a data URL they mean the
   same, and a picture fill already drew the same text. `patternLayers.test.js` holds an SVG tile
   with `rgba(…)` and `url(#…)` drawn.
7. **The grid is drawn on the editor's canvas only**: not in Preview, on the Designer's stage or in
   the exported player (`PanelPreviewSurface` keeps the prop it was handed and draws nothing with it;
   `Player.svelte` works none out). Snapping is unchanged, and a new panel still starts with it on,
   since on the canvas it is the aid it was meant as.
8. **A drag's span goes to 20,000 pixels** (`DRAG_SPAN_MAX`); the wheel's stays at 4,000 notches
   (`WHEEL_SPAN_MAX`), as do the pointer's and a value's, where 4,000 was never short.
11. **A gradient stop reads CSS's colour forms** (`gradientCSS.js` `gradientStopCSS` and `stopRGB`):
    `rgb()`, `rgba()`, `hsl()`, `hsla()` and the named colours, through the reader scripts' colours
    already used, moved into `utils/cssColours.js` so the drawing code does not import the scripting.
    Hex is drawn as it was; text no form reads is drawn as it was, which is to say as nothing.
    `gradientPaint.test.js`.
12. **A Transform clip can turn and scale about a point of its own.** The clip's settings have
    **Turns about**: its middle (the default, stored as nothing), an edge's middle or a corner,
    stored as `origin: { x, y }` in fractions of the box on the clip's effect and read by
    `keyframeAnimation.js` `readOrigin`. It is offered on a clip that moves the whole control; a
    part's frames still turn about the part's middle. The control is the hard case: its frames
    are CSS's own `scale`, `rotate` and `translate` on the same element as its `transform` (where it
    sits, its rotation, its tilt), and an element has one `transform-origin` for both. So with an
    origin set, the control's own transform is written about the middle by hand
    (`translate(d) … translate(-d)`, `CanvasControl` `canvasTransformCSS`) and the origin is the
    frames'. When several clips move one control, the last one that names an origin sets it, and a
    clip that names none leaves it, so the Storm's thunder (a jitter on the same pines) does not swing
    them about their middle. `sceneModel.test.js` and `keyframeAnimation.test.js`.

    Storm's pines use it: each is drawn in a box its own height, turning about **Its foot**, where
    the last version drew each in the top half of a box twice its height. In Preview, swept both
    ways, the pines' boxes keep their foot to the pixel (632, 632, 631) from +4.8° to −2.9°.

Left for later: 9 and 10 (3, the wheel through a control, is repaired above), which are the
[performance record's](animation-performance.md) item 2 and its item 10. Repaired next, there: what
a write wakes (9), which eased 10; what is left of both is the written control's own cost.

## Open

Nothing for the owner at present.
