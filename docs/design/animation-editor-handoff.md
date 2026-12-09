# The animation editor after the Components showcase — handoff

Written 2026-12-01, at the end of the session that gave all 47 components their motion
(`docs/design/component-presets.md`). Branch: `claude/eloquent-bohr-xxut2h`, head `e2158a78`, pushed and
verified locally (build, node suite, 99 browser checks, 96 harness cases). **This work is not on the default
branch**: start from that branch (see [Prompt for Claude Code](#prompt-for-claude-code)).

Paste the section [Prompt for Claude Code](#prompt-for-claude-code) to start the next session.

**Items 0 to 5 are done**, on `claude/new-session-9v4p0l`: see [Where it stands](#where-it-stands), which
ends on what stays per component by design.

---

## Why this exists

The owner asked, once every component had its motion, what to improve or add in the animation editor
itself. The editor was looked at in the running app (Chromium, the showcase panels, screenshots), and each
finding below was then checked in the code. The biggest problems are new: the showcase work put most of the
components' motion somewhere the editor does not look.

Three surfaces make up the animation editor, and the findings touch all three:

| Surface | Where | What it is |
|---|---|---|
| The Animation tab | Display dock, tab "Animation": `components/AnimationTab.svelte` (1,566 lines) and `components/animation/` | One control's animations: list, settings, frames or tracks, easing strip, presets strip, Library… |
| The preset library | `components/animation/PresetLibrary.svelte`, `stores/animationPresetLibrary.js` (`COMPONENT_PRESETS`, `applyAnimationPreset`) | Mine, This panel, and the 47 components' built-ins, applied linked |
| The Animation Designer | File › Animation Designer: `components/animationDesigner/AnimationDesigner.svelte` (835 lines), `utils/sceneModel.js` | Panel scenes on a timeline, an effects library, and the controls' own animations as scenes |

And one more place a control's motion now lives: **each component's own section**, edited in the inspector
under a "Motion" block (`sections/<X>Editor.svelte`, fields in `models/inspectorFieldSets.js`
`<X>_MOTION_FIELDS`, defaults in `models/sectionDefaults.js`). That is where 515 of the built-in presets
write. See [Where each component's motion lives](#where-each-components-motion-lives).

Paths below are under `CE/web/src/CE_Application/` unless they start with `CE/`, `docs/` or `tools/`.

---

## The findings, and what to build

Item 0 is a bug the showcase work shipped, found while writing this; fix it first. Items 1 to 5 are in the
order the owner was given them; the recommended order of work is [below](#order-of-work).

### 0. Eight components' Motion settings cannot be opened in the inspector

**Seen**, in the editor, selecting a showcase control of each type and reading the inspector's rail:

| Type | Rail | Its motion section |
|---|---|---|
| Image | Core, Transform, Background, Border, Effects, Animations | `Image`: no tab |
| Progress bar | Core, Transform, Background, Border, Text, Meter, Effects, Device, Animations | `Progress`: no tab |
| Label | Core, Transform, Background, Border, Text, Content Layout, Icon, Effects, Animations | `Label`: no tab |
| Container | Core, Transform, Background, Border, Children, Mouse, Grid, Effects, Animations | `Frame`: no tab |
| Tab container | …, **Pages**, … | `TabContainer`: reachable, for comparison |

The inspector shows a section only through a rail tab (`allComponentTabs` in `panels/PropertiesPanel.svelte`,
dispatched by tab id in `panels/SectionRenderer.svelte` through `panels/sectionEditorLoaders.js`). The showcase
added editors for eight sections without adding tabs for them: `Label` (`sections/LabelEditor.svelte`),
`Combobox`, `TextInput`, `Spinner` (Number and Range), `Progress`, `Image` and `Frame` (Group and Container).
Each is registered in `sectionEditorLoaders.js` under its lowercase name and nothing ever asks for it. `label`
is worse: the object has the key **twice**, `label: () => import('../sections/LabelEditor.svelte')` and, later,
`label: () => import('../sections/SliderLabelEditor.svelte')` for the slider's Labels tab; the later wins, so
the Label section's editor cannot load even by id. So for those eight components the Motion fields can be set
only by applying a preset, and the editor manual's "has a Motion section of its own" is not true in the app.
(`Listbox`, `Shape`, `TabContainer` and `ScrollArea` already had tabs, which is why their Motion blocks work.)

**Why nothing caught it.** `test/propertiesTabCoverage.test.js` checks one direction only: every rail tab has
an editor. Not that every editor has a tab, nor that the loader object has no duplicate key.

**Fix.** Tabs in `allComponentTabs` for the eight (ids matching the loader keys; give the Label section's a
key of its own, e.g. `labelmotion`, since `label` is taken by the slider's Labels tab), icons and labels in
the rail's style (the existing Motion sections' tabs are named for the component: Pages, Scroll, Shape,
Listbox). Then the converse test: every loader key is some tab's id (or listed as embedded elsewhere, with the
reason), and no key appears twice in `sectionEditorLoaders.js`. Run the behaviour harness after
(`npm run test:component-behavior`): its cases drive the inspector.

### 1. Half the component motion is invisible once applied

**Seen.** The 47 components carry **955 built-in presets**; **515 of them only switch on a component's own
settings** (they have `fields` and no `animations`), 405 only add animations, 35 do both. Applied, a
settings-only preset shows nowhere animations are listed. On `CE/panels/Components/Tab container/Tab
container Strip.cepanel` the container named **Slide** wears the Slide preset (`TabContainer.indicator`) and is
paged by its Tour demo, visibly moving, and:

- the dock's Animation tab says **"No animations yet. Name one below and add it."**;
- the inspector's Animations rail entry (`sections/AnimationsEditor.svelte`) says **"0 animations"**;
- its motion is under **Pages › Motion** (the TabContainer section's editor), a different rail entry, and
  for the next component a different one again (Scroll for a Scroll area, Shape for a Shape, Joystick for an
  XY pad; and, until item 0 is fixed, none at all for eight of them).

**Build.** A **Motion** block in the Animation tab for a control whose type has a motion section: what of it is
on (each switch and the demo, in words, the same labels as the inspector's fields), editable in place with the
same `FieldList` and field set the inspector uses, so there is one definition; a line saying where else it is
edited. The tab's count and the inspector's Animations count include it ("2 animations, 3 motion settings"),
so "No animations yet" is never said of a control that moves. Under reduced motion the block still lists what
is on.

**Where.** `components/AnimationTab.svelte` (the Animations column and the Editor column), the field sets in
`models/inspectorFieldSets.js` (`FIELD_SETS` maps a section to its fields), `sections/AnimationsEditor.svelte`.
The control's motion section is the one named in the registry of item 5; until that exists, `FIELD_SETS`
keys that end in `_MOTION_FIELDS` sets, together with the table below, say which section a type has.

**Check.** A browser check on a showcase panel: select Slide, open the dock's Animation tab, the Motion block
lists Slide and Tour; turn Slide off there and the inspector's Pages › Motion shows it off (one write, one undo
step). Extend `browser-checks/animationTab.mjs` (it runs on a fixture page, `browser-checks/animationTab.html`)
or add a check that boots the editor with `browser-checks/behaviourKit.mjs` as the showcase checks do.

### 2. Those presets are not tracked once applied

**Seen.** `applyPresetPatch` (`utils/animationPresetModel.js`, around line 1263) writes a preset's `fields`
straight into the control's sections and records a link only on the **animation nodes** it adds
(`LINK_KEY`, `utils/animationPresetFormat.js`). `applyAnimationPreset` (`stores/animationPresetLibrary.js`,
around line 248) says so on purpose: "Settings alone leave nothing that follows the preset: nothing for the
panel to carry it for." The consequences, seen in the app:

- the library's **This panel** says **"This panel uses none"** on the Tab container Strip panel, where three
  controls wear Tab container presets (its counts come from `presetLink` on Animations nodes only);
- nothing says which preset a control is wearing; there is no Remove that switches its settings back off;
- a newer revision of such a preset cannot reach the controls that wear it (`PresetLinkCard.svelte`'s
  Update / Apply to preset / Detach exist for animation links only).

**Build.** A link for settings, recorded when a preset with `fields` is applied: which preset, which revision,
which fields it set and to what. With it: This panel counts and carries these presets; the Motion block of
item 1 shows "from Tab container › Slide" with the same Revert / Apply to preset / Detach as
`PresetLinkCard.svelte`; Remove sets the preset's fields back to their section defaults where they still hold
the preset's values (what the author changed since is theirs, the rule `utils/authorsStateValue.js` already
applies to states).

**A decision to make first** (ask the owner if it is not clear-cut). Where the link lives:

- *A new kind of node in the Animations section* (`kind: 'settings'`, carrying `fields` and the link). It
  shows up wherever animations are listed, which is most of item 1 for free, but **every reader of
  `Animations` would see a new kind**: 66 files under `CE/web/src` mention it and at least 15 walk its nodes
  directly (`grep -rln "Animations\._children\|Animations?\._children\|getSection([^)]*'Animations')"
  CE/web/src`), among them the transition catalogue (`utils/interactionRuntime.js`), the
  keyframe player, the text effects, the loop budget, the scene list (`utils/sceneModel.js` filters by kind
  already), the script API (`scripting/panelRuntime.js`, `scripting/panelApi.js`), the custom-component
  packager, and in C++ `CE/src/Scripting/ScriptRuntime.cpp` (`tickAnimations`). Each must skip it.
- *A small record beside the section* (say `_children.<Section>.__preset = { id, revision, fields }`, or one
  map on the control). Nothing that reads animations sees it; the save format's difference-from-defaults
  (`stores/panelModel.js`) must keep it, the exporters must carry or drop it deliberately, and the
  properties panel must not show it as a field.

The second is the smaller blast radius; the first gives item 1 for less code. Measure before choosing: list
what each reader does with an unknown `kind` today.

**Check.** Node tests beside `test/animationPresets.test.js`: apply a settings preset, the link is there,
This panel counts it, Remove restores the defaults and keeps an author's change, a revision bump offers the
update, save and reopen keep the link (`stores/panelModel.js` serialize / deserialize), an exported plug-in
payload is unchanged by it (`tools/scripts/prepare-export-panel.mjs` over a panel before and after).

### 3. The library does not scale to 955 presets

**Seen**, with a Tab container selected and Library… open:

- it opens on **Knob, 49 built-in presets**; the Tab container's 13 are the 44th of 47 sections, below about
  900 entries; the order is `COMPONENT_PRESETS`' (the order the showcase was built in);
- **no search** (the only inputs in `PresetLibrary.svelte` are the Save form's);
- no "fits this control": `presetFitsTypes` is used for the Save form's "Goes on …" line only, and a preset
  that will be refused (`applyPresetPatch`'s reason) says so only after Apply;
- **settings-only presets have an empty preview**: `utils/effectPreview.js` `previewKind` draws keyframes,
  text and value effects on a stand-in and returns `none` for anything else, so 515 rows show a blank square.

**Build.** Open on the selected control's own component, expanded, the others collapsed under their names;
a search over name, what, how and group; for each row the fit against the selected control as it is drawn
(the same `applyPresetPatch(…, { drawn })` reason), refused rows dimmed with the reason in words, not hidden;
and a preview for settings presets that draws **the real control** with the preset's fields applied to a copy,
live (`editor/CanvasControl.svelte` with a preview session, the way the showcase tiles play in Preview), at
card size. That last is the expensive one; a still picture of the control with the motion on is a fallback.

**Check.** `browser-checks/animationTab.mjs` already asserts the built-in rows' order and groups
(`window.__anim.builtinRows()`); it will need the new order. A check that selecting a Scroll area opens the
library on Scroll area, that "glide" finds Scroll area › Glide, and that a Tab container with one page shows
the Strip presets refused with "has one page: add a page".

### 4. The Animation Designer does not see any of it

**Seen** on `CE/panels/Components/Knob/Knob Touch.cepanel`:

- its library has the generic effects only (Text, Swap, Move, Paint, Pattern, Value, Mine, Scenes); none of
  the 955 component presets can be reached from the Designer;
- its **Controls' own** list shows Glow, FocusRing and Sheen and not Lift, Grip or Readout:
  `controlScenes` (`utils/sceneModel.js`, around line 229) keeps kinds `keyframes`, `text` and `value` only.
  Lift, Grip and Readout are transitions (they ease a state change, which has no place on a scene's clock),
  so leaving them off the timeline is right; leaving them out of sight is not. Component motion (item 1) is
  not there either.

**Build.** In the Designer's library, the built-in presets grouped by component, applied to the control
selected on the stage (the same `applyAnimationPreset`, so links and refusals are the same); in Controls'
own, each control's transitions and its motion settings listed under it, read-only with a link to the
Animation tab, kept off the timeline.

**Check.** A browser check on the Designer (none exists yet for its library): open Knob Touch, Lift is listed
under Controls' own and is not a timeline clip; applying Knob › Glow from the Designer's library adds it as
the tab's Library… would.

### 5. Each new component costs more than it should

**Seen.** Adding a component's motion meant touching the same dozen places by hand, every time:

- `utils/animationPresetModel.js` `applyPresetPatch`: one line chaining **40** refusal functions with `||`;
  `presetNeeds`: a line per section;
- `utils/animationPresetFormat.js`: **40** `<X>_FIELD_WORDS` / `<X>_FIELD_SWITCHES` blocks and a pair of
  `else if` lines each in `cleanPreset`;
- `editor/PanelPreviewSurface.svelte`: **41** `apply<X>MotionSource` functions, nested one inside the next in a
  single `return` (around line 883), each injecting `__testSignals` into its section the same way;
- `editor/CanvasControl.svelte`: per component, the section read, `…Live`, the overlay mount;
- `models/inspectorFieldSets.js` (35 `_MOTION_FIELDS` sets and `FIELD_SETS`), `models/sectionDefaults.js`,
  `models/componentTypes.js` sections, `panels/sectionEditorLoaders.js`, the section editor's Motion block;
- `stores/animationPresetLibrary.js` `COMPONENT_PRESETS`; `tools/scripts/qa/sheets/properties.mjs` `EXEMPT`;
  `utils/sceneryModel.js` `isScenery` and `utils/sceneryCompile.js` `MOTION_AT_REST` where the type is scenery;
- the order tests: `test/{button,slider}AnimationPresets.test.js`, `test/{choice,knob,lcd,meter}Presets.test.js`,
  `test/keyboardShowcase.test.js`, `test/showcaseCollections.test.js`, `browser-checks/animationTab.mjs`
  (`builtinRows`), `browser-checks/runAll.mjs`, CLAUDE.md's check count.

Missing one is how this session lost time: a preset order test, a scenery rule (a moving Label folded into
the still ground), a scenery compiler that refused every Image and Group once they gained a section, and a
Shape renderer change that broke the behaviour harness's `svg.shape > path`.

**Build.** One registry, a component's motion described once: its type(s), its section, its field set, its
demos, its refusal function, whether it is scenery, whether its Preview source injects `__testSignals`. Then
`applyPresetPatch` folds over the registry's refusals, `cleanPreset` reads each section's words and switches
from the field sets (they already carry `table` for selects and `kind: 'toggle'`), `PanelPreviewSurface`'s
41 sources become one loop over the registry for the plain ones (the meter-, LCD- and keyboard-style value
sources that compute a value stay as they are), and the order tests read the registry instead of each
hard-coding the last component. Do it with item 1 or 2, which touch the same files; do not do it alone, and
keep each step's suite green (`npm run test:all` covers the order tests and the format).

**Check.** The full suite and the 99 browser checks unchanged; a test that every registry entry's section is
in its type's `sections`, has a field set and defaults, and that `cleanPreset` keeps exactly its words and
switches (the per-component tests already assert this one component at a time:
`test/<x>Motion.test.js`, "files keep its words and switches").

---

## Order of work

0. **Item 0**, on its own commit: the eight missing tabs and the converse coverage test. Small, and a bug.
1. **Items 1 and 2 together**, deciding item 2's storage first. They are one change to the model and close the
   "it moves but says nothing" gap. Fold in item 5's registry as far as these files need it.
2. **Item 3**, the library: search, open on the selected control, fit and refusal shown, then previews.
3. **Item 4**, the Designer.
4. Whatever of item 5 is left.

Each step usable on its own, verified locally, then pushed (CLAUDE.md).

---

## Where it stands

Second session, 2026-12-01, branch `claude/new-session-9v4p0l` (started from `e04fa884`).

**Item 0, done** (`1f1085d6`). Seven sections, not eight (Label, Combobox, TextInput, Spinner, Progress,
Image, Frame; nine types): each has its rail tab, the Label's editor is registered as `labelmotion`, and
`propertiesTabCoverage.test.js` holds the converse (every loader key is a tab's, none repeated).

**Item 2's choice: a record beside the animations, not a node among them.** Measured first, the owner
then chose. Some 44 places read the Animations section; about 23 would have had to learn to skip a
`kind: 'settings'` node, and four would have broken outright: the runtime takes any unknown kind for a
transition on purpose (`interactionRuntime.js`, `buildTransitionCatalog`), the tab offers it as one and a
click on Kind makes it one, `cleanPreset` refuses a whole preset holding an unknown kind (Save as preset
would fail silently, an older CEditor would drop the preset), and a script's `ce.panel.define` refuses
the node's `fields`. A key on the section survives save, reopen and export as it is. So:
`Animations.presetSettings = { <preset id>: { revision, fields } }` (`utils/presetSettings.js`), which
nothing that walks the nodes sees; `presetSettings` is a reserved animation name, and the text editor's
misspelt-key check knows it (`stores/documentShape.js`, `OPEN_MAPS`).

**Items 1 and 2, done.** `applyPresetPatch` records the link; Apply carries a settings preset in the
panel; This panel counts what follows it (`presetFollowerCounts`); Revert, Clear overrides, Detach,
Remove, Apply to preset, Update and Bring it in work on settings (`stores/animationPresetLibrary.js`).
Remove puts back each setting the control still holds as the preset set it, to the type's pristine
value (`pristineValueAt`), unless another followed preset set it the same. The Animation tab has a
**Motion** row above the animations (`components/animation/MotionBlock.svelte`, `SettingsLinkCard.svelte`),
and its count and the inspector's Animations summary count the motion. An export leaves the links out,
and the presets kept for settings alone (`withoutSettingsLinks`, in `serializePanelForExport`): a panel
exports as it would with the same settings set by hand (`test/presetSettings.test.js`). The showcase's
generator applies as the library does, so every Components panel was regenerated: its controls carry
their links, and the panel the presets (`browser-checks/motionBlock.mjs` reads the Tab container Strip
panel).

**Item 5, begun.** `models/componentMotion.js` is the registry as far as items 1 and 2 needed it: each
motion section, the types that carry it, its inspector tab and label, and its fields in groups.
`test/componentMotion.test.js` holds it to the types, the inspector's tabs and every section a built-in
preset sets. For one definition, four editors now draw their Motion block from field sets (XY pad,
Envelope, Step Sequencer, Drum Pads, `e1b25355`). Three still draw theirs by hand (LCD, Pixel Display,
Keyboard): FieldList has no segmented picker, scrubber or percent number, so their fields are described
in the registry and the test holds them to the editors' keys, labels and choices; adding those widgets
to FieldList would let the editors read the registry's description too. Not yet in the registry: each
component's refusal, `cleanPreset`'s words and switches, its Preview source, its scenery rule, the order
tests.

**Item 3, but its previews.** The library opens on the control's own component, first and open, the
others closed under their names and drawing no rows (`presetComponentOf`: each entry's `type`, and the
Knob's, Slider's and Button's own); a search over name, how, what, group and component finds presets in
all of them; each row shown carries the reason Apply would give, judged as the set draws the control
(`presetRefusal`, which `applyPresetPatch` now uses too: its 40 refusals are a list, `DRAWN_REFUSALS`),
dimmed with its Apply off when the tab's control is all it would go on. `test/presetLibraryOpen.test.js`
and `browser-checks/presetLibrary.mjs` (a Scroll area opens on Scroll area, "glide" finds it and says an
empty area will not take it, a one-page Tab container refuses Strip until it has a second page). On the
way: a control with no Animations section showed only "has no animations"; with motion of its own it now
shows its Motion block there too.

**Item 3's previews.** A preset of settings alone that fits has ▶ where the rest show a preview: the
control itself under the row, the preset laid on a copy, drawn by the preview surface on a panel of its
own so its motion plays (`components/animation/SettingsPreview.svelte`); the copy's ids are its own, so
its sessions are not the control's, and no pointer reaches it.

**Item 4, done.** The built-in list is one component, `BuiltinPresetList.svelte`, shown by the tab's
Library… and by the Designer's library under **Components**, judged on the control picked on the stage.
With the Designer in front its panel is not the active one, so `applyAnimationPreset` takes `{ panelId }`;
the Designer keeps the controls a preset went on whole in its undo snapshot, with the panel's presets, so
one undo takes a preset off. **Controls' own** gains **Off the timeline** (`componentMotion.js`
`controlsOffTimeline`): each control's transitions and own motion, read only, with **Animation tab**.
`browser-checks/designerLibrary.mjs`, on Knob Touch.

**Item 5, done.**
- `utils/motionSources.js` says once, for the preview surface and the scenery, which sections hold a
  component's own motion, who carries them and whether they move: the surface's ten
  `apply<X>MotionSource` functions are one loop over it, `isScenery`'s per-component lines and the
  compiler's `MOTION_AT_REST` read it. It is light, since the player draws with the same surface.
- `cleanPreset`'s forty components of `else if` lines are `SECTION_FIELD_RULES`, a list of their tables.
  The tables themselves stay: they are the contract for a file from someone else, narrower than the
  inspector, not derived from it.
- The seven tests that spelt out all 47 components' order assert `test/support/componentOrder.js`.
- FieldList draws segmented buttons, scrubbers and percent numbers, so the LCD's, the Pixel Display's
  and the Keyboard's editors draw their motion from the registry's groups too: every motion field is
  defined once. Their HTML was compared before and after in each state; the same.
- `applyPresetPatch`'s forty refusals are a list (`DRAWN_REFUSALS`, item 3).

**What was left, and what became of it.**
- **The canvas's overlays.** This record said "thirty-odd"; there are eight (Label, Combobox, Text input,
  Number and Range, Tab container, Scroll area, Image, Group and Container). The other components draw
  their motion inside renderers of their own, which `editor/CanvasControl.svelte` mounts once each by
  `ownRenderer`. What each of the eight read twice over, the section's motion read whole and whether it
  plays, is `motionSources.js` `motionDrawn` now, so a component's motion reader and its test of being on
  are said once, for the surface, the scenery and the canvas; `componentMotion.test.js` holds the canvas to
  it. The rest stays per component, on purpose: the section is read from different stages of the drawing
  (a Spinner's and a Tab container's from the control as the surface gives it, so their Demos cannot feed
  themselves; a Label's and a Text input's from the control as drawn), the Combobox is told by its source's
  Behavior, and each overlay sits at a place of its own in the markup with props of its own. Giving them one
  shape would redesign eight overlays and change nothing they do.
- **The thirty value sources** in the preview surface compute a value from the session, each its own way:
  they stay, as this record said they should.
- **`animationTab.mjs`** works its built-in rows out from `COMPONENT_PRESETS` and holds their order to
  `test/support/componentOrder.js`: a new preset or a new component needs no line there.

**What a new component still writes**: its preset tables (the file contract), its refusal, its entry in the
registry and in `motionSources.js`, and, when its motion is an overlay on the canvas, its `motionDrawn` line
and its mount. The tests above say when one is missing.

## Where each component's motion lives

The section a component's presets write (`fields` paths' first segment), and how many of its presets are
settings-only. Knob, Slider, Button and Choice group predate the showcase's motion sections: their presets are
animations and states, a few with fields beside them (`Behavior`, `Parts`, `Text`), none settings alone.

| Component | Section | Settings-only / all |
|---|---|---|
| Knob | Behavior, Parts, Text | 0/49 |
| Slider | Behavior, Parts, Text | 0/49 |
| Button | — | 0/52 |
| Choice group | — | 0/30 |
| Meter | Meter, Parts, Text | 5/41 |
| LCD | Display | 26/26 |
| Keyboard | Keyboard | 17/27 |
| Pixel Display | Pixel | 37/42 |
| Envelope | Envelope | 19/24 |
| XY pad | Joystick | 24/29 |
| Step Sequencer | StepSequencer | 19/24 |
| Pitch and mod wheels | Ribbon | 17/22 |
| Drum Pads | DrumPads | 16/21 |
| Crossfader | Crossfader | 14/19 |
| Chord Pad and Arp | ChordPad, Arp | 13/18 |
| Note Ribbon | NoteRibbon | 13/18 |
| Transport | Transport | 12/17 |
| Matrix | Matrix | 9/14 |
| Looper | Looper | 13/18 |
| Macro | Macro | 14/19 |
| Turing machine | Turing | 13/18 |
| Recorder | Recorder | 13/18 |
| Orbit | Orbit | 12/17 |
| Kinetic | Kinetic | 12/17 |
| Constellation | Constellation | 11/16 |
| Timbre | Timbre | 11/16 |
| Router | Router | 11/16 |
| Phrase | Phrase | 10/15 |
| Setlist | Setlist | 9/14 |
| Harmoniser | Harmoniser | 9/14 |
| Split Zone | SplitZone | 9/14 |
| Constraint | Constraint | 9/14 |
| Numpad | Numpad | 9/14 |
| Panic | Panic | 7/12 |
| Touch strip | Ribbon | 10/15 |
| Label | Label, Text | 6/21 |
| Combobox | Combobox | 8/17 |
| Listbox | Listbox | 12/17 |
| Text input | TextInput | 8/13 |
| Number, Range | Spinner | 8/13 each |
| Progress bar | Progress | 7/12 |
| Shape | Shape | 7/12 |
| Tab container | TabContainer | 8/13 |
| Scroll area | ScrollArea | 8/13 |
| Image | Image | 6/11 |
| Group and Container | Frame | 6/11 |

Regenerate the numbers with a few lines over `COMPONENT_PRESETS` (count, per component, entries whose
`preset.fields` is non-empty and `preset.animations` empty), under `node --import ./test/support/
register-svelte.mjs` from `CE/web`.

---

## How to look at it

The findings were taken from the editor booted by `browser-checks/behaviourKit.mjs` (the showcase checks'
harness), with a showcase panel opened as File › Open does. A script for that, in `CE/web/browser-checks/`
(the kit resolves the dev server from there), run with
`CHROMIUM_PATH=/opt/pw-browsers/chromium node browser-checks/<script>.mjs <out-dir>`:

```js
import { readFileSync } from 'node:fs';
import { boot } from './behaviourKit.mjs';
const OUT = process.argv[2];
const kit = await boot({ width: 1900, height: 1150 });
const { page } = kit;
const open = (rel) => page.evaluate(async ({ text }) => {
  const { deserializePanel } = await window.__ceImport('/src/CE_Application/stores/panelModel.js');
  const { addPanel } = await window.__ceImport('/src/CE_Application/stores/panels.js');
  const panel = deserializePanel(text, '/tmp/x.cepanel', null);
  addPanel(panel);
  return Object.fromEntries(panel.controls.map((c) => [c._children.Core.name, c._children.Core.id]));
}, { text: readFileSync(new URL(`../../panels/Components/${rel}.cepanel`, import.meta.url), 'utf8') });
const select = (id) => page.evaluate(async (id) => {
  (await window.__ceImport('/src/CE_Application/stores/panels.js')).selectComponent(id);
}, id);
// The dock's tabs and the inspector's rail are both role="tab"; match the dock's by its exact label.
const dockTab = (name) => page.locator('[role="tab"]').filter({ hasText: new RegExp(`^\\s*${name}$`) }).first();
try {
  const ids = await open('Tab container/Tab container Strip');
  await kit.settle(800);
  await select(ids.Slide);
  await page.getByRole('button', { name: /DOCK/i }).first().click();
  await dockTab('Animation').click();
  await kit.settle(1200);
  await page.screenshot({ path: `${OUT}/tab.png` });
  await page.locator('button[data-library]').click();          // Library…
  await kit.settle(1200);
  await page.screenshot({ path: `${OUT}/library.png` });
  await page.evaluate(async () => (await window.__ceImport('/src/CE_Application/stores/panels.js')).openAnimationDesigner());
  await kit.settle(1500);
  await page.screenshot({ path: `${OUT}/designer.png` });
} finally { await kit.close(); }
```

Do not commit such a script under `browser-checks/` unless it becomes a check in `runAll.mjs` (and then
CLAUDE.md's count follows).

---

## Traps this session fell into

- **Chromium checks flake under load.** Run a check alone (`CEDITOR_TEST_JOBS=1 node browser-checks/
  runAll.mjs <name>`) before reading a failure as real; slider, button, wheel, crossfader and LCD all failed
  once with the machine busy and passed alone. Do not run your own browser checks beside `npm run
  test:browser` or the harness.
- **Svelte scopes animation names** (`s-<hash>-name`, and a hash can hold a dash): match with `endsWith`.
- **WebKitGTK scenarios** (`browser-checks/webkitgtk/meterButtonParts.py`): restart the Vite dev server after
  editing a component it served, or the scenario runs stale copies ("No document open"); `unset TMPDIR`.
- **A setting that follows a set's token** (`'{accent}'` in `models/controlSetCoverage.js`) changes every
  shipped set file: `node --import ./test/support/register-svelte.mjs scripts/export-control-sets.mjs`
  from `CE/web`, then `scripts/export-showcases.mjs --check` to see no showcase panel went stale.
- **A new section** needs `node tools/scripts/gen-colour-fields.mjs --write` (the C++ colour table), an
  `EXEMPT` entry in `tools/scripts/qa/sheets/properties.mjs`, and, on a scenery type, the rules in
  `utils/sceneryModel.js` and `utils/sceneryCompile.js` (`MOTION_AT_REST`).
- **The behaviour harness reads DOM structure** (`browser-checks/componentBehavior.mjs`): a renderer that
  wraps an element it reads (`svg.shape > path`) times out there and nowhere else.
- Manual and help: `npm run docs:editor` and `npm run docs:help` from `CE/web` after editing
  `scripts/editor-manual.template.md`.
- **On a four-core machine the browser run outlasts thirty minutes** (two workers): a command run in the
  background is stopped at its limit, part way. Give it a longer one, or run the checks it did not reach
  by name (`node browser-checks/runAll.mjs <name> …`, after `npx vite build --config
  browser-checks/vite.config.mjs`).
- **Do not edit sources while a browser check runs on the dev server**: it serves the edit to the check.
- **The Components showcase applies presets as the library does** (`scripts/componentPanels.js` `wear`): a
  change to what Apply writes makes every Components panel stale (`showcaseCollections.test.js`). Run
  `scripts/export-showcases.mjs` and read the diff before committing it.

---

## Prompt for Claude Code

```
Read CLAUDE.md, then docs/design/animation-editor-handoff.md, "Where it stands" first. The work is on
the branch claude/new-session-9v4p0l, not on the default branch: fetch it and start your branch from
it (git fetch origin claude/new-session-9v4p0l && git checkout -B <your branch> FETCH_HEAD).
Items 0 to 5 are done; "Where it stands" ends on what stays per component by design and what a new
component still writes. The next assignment is docs/design/hover-for-every-control.md: start there.
Look at the editor in the running app as "How to look at it" shows, before and after.
Verify locally before pushing (npm run test:all, npm run build, npm run test:browser,
npm run test:component-behavior; rerun a failed browser check alone before reading it as real),
commit in the repo's voice, and ask before anything that widens CI.
```
