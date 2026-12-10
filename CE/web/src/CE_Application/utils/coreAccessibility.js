// Resolvers for the two Core fields that describe a control in words rather than in pixels:
// the hover tooltip and the screen-reader label.
//
// Both shipped in the model and in the Core tab long before anything read them, and both are the
// kind of field a user tries early: every other editor on the panel has working hints, and an
// accessibility label that does nothing is worse than one that is missing, because it reads as
// done. The Core tab states what each promises, and those sentences are the specification:
//
//   Tooltip   "Hover text shown over the control in preview and in the player."
//   A11y      "Screen-reader label, when the visible text is not descriptive enough."
//
// IN PREVIEW AND IN THE PLAYER, NOT ON THE EDITING CANVAS. A tooltip that appeared while you were
// dragging controls around would cover the thing you were positioning, and the canvas already
// carries the name. The player and the preview are the same surface — `Player.svelte` renders
// `PanelPreviewSurface` — so one gate covers both, which is also why neither needs a second
// implementation to drift from the first.
//
// Nothing here touches the DOM. The surface turns these into a `title` attribute and an
// `aria-label`, exactly as it already does for role, tab index and the aria value attributes.

/** The author's hover text, trimmed. '' means the control has none and no attribute is written. */
export function resolveTooltip(control = null) {
  return String(control?._children?.Core?.tooltip ?? '').trim();
}

/**
 * The accessible name for a control: the author's text when they wrote one, else the caller's.
 *
 * THE AUTHOR'S TEXT WINS, which is the whole point of the field and worth stating because the
 * surfaces already compute a name of their own — `<name> preview` — and that generated string was
 * being emitted over the top of whatever the author had typed. A field whose value is silently
 * discarded by a default is the same defect as one nothing reads; it just takes longer to find.
 *
 * The fallback is passed in rather than built here because it differs by surface and by element:
 * the control root says "<name> preview", a spinner's inner input says "<name> value". Both should
 * defer to the author, and neither should have to know how the other phrases itself.
 */
export function resolveAriaLabel(control = null, fallback = '') {
  const authored = String(control?._children?.Core?.screenReaderText ?? '').trim();
  return authored || fallback;
}

/**
 * Whether this control needs a role of its own to carry an accessible name.
 *
 * A NAME ON A ROLE-LESS ELEMENT IS NOT ANNOUNCED. `aria-label` on a plain `<div>` is ignored by
 * screen readers, because a generic element has no name to give — so on a control the preview does
 * not treat as interactive (a display, a decorative shape) the author's text would be written into
 * the DOM, be visible in the inspector, and reach nobody. That is exactly the shape of failure this
 * field already had, moved one layer down, and it is the reason this function exists rather than
 * the surface simply writing the attribute and hoping.
 *
 * `img` is the role for it: the conventional way to say "this graphic carries this meaning", which
 * is what a meter or an annotated shape is to somebody who cannot see it. It is only ever applied
 * when the author has actually written a label AND the surface has no role of its own to give —
 * so it can never displace a slider's or a button's semantics, and a control with no label is left
 * exactly as it was.
 */
export function needsImageRole(control = null, previewRole = '') {
  return !String(previewRole ?? '').trim()
    && String(control?._children?.Core?.screenReaderText ?? '').trim() !== '';
}

/**
 * The role Preview gives a control with nothing to operate, or undefined for any other control,
 * whose Behavior (or whose own renderer) decides.
 *
 * A MISSING BEHAVIOR SECTION IS NOT A TRIGGER. The surface read it as one (`family ?? 'trigger'`),
 * so every live Label, Image, Shape, Background, Meter and Progress bar was `role="button"` with a
 * Tab stop and a hand cursor: a screen reader announced each legend as a button, and Tab stopped on
 * each one on its way to the next real control, the stop a display is refused for the same reason
 * (`mouseBehavior.js isFocusableFor`). These six have no behaviour and nothing a click or a key
 * changes, so they get no role. '' leaves `needsImageRole` above to make one an `img` when its author
 * wrote it a screen-reader name, which is the case that function was written for and never reached:
 * the button role came first.
 *
 * A Group and a Container hold controls, so they are a 'group'. Their Mouse section already kept
 * them off the Tab order; it was the announcement that was wrong.
 *
 * NOT HERE, ON PURPOSE: the LCD and the Pixel display, whose edit zones the keys drive; the Tab
 * container and the Scroll area, which switch and scroll; and the performance controls, which have
 * no Behavior section either and take the pointer and the keys. They keep the role and the stop they
 * had. One of the six that has grown a Behavior section is decided by it, like any other control.
 */
const NOTHING_TO_OPERATE = new Set(['Background', 'Label', 'Image', 'Shape', 'Meter', 'ProgressBar']);
const HOLDS_CONTROLS = new Set(['Group', 'Container']);

/**
 * What a screen reader calls a performance control, or '' for any other control.
 *
 * The performance controls have no Behavior section, so Preview read each as a trigger and announced
 * it as a button: "Lead keys, button", "Filter XY, button". None is one. Each is a surface the pointer
 * plays (some take keys too: the Arp's patterns, the Step Sequencer's, the Envelope's points), so each
 * keeps its Tab stop and becomes a `group`, with `aria-roledescription` saying what kind: "Lead keys,
 * piano keyboard". A group may be focusable, and the description replaces the word a reader says for
 * the role. The names are the ones the Animation Designer's library gives the components.
 *
 * NOT HERE: the Panic, which is a button and is announced as one; and the wheels, the strip and the
 * Crossfader, which hold one value each and would be sliders if Preview gave them a value to read.
 * They are described as what they are meanwhile ("pitch wheel"), not as sliders without a value.
 */
const PERFORMANCE_KINDS = Object.freeze({
  Keyboard: 'piano keyboard', VectorJoystick: 'XY pad', DrumPads: 'drum pads', StepSequencer: 'step sequencer',
  Envelope: 'envelope', PitchWheel: 'pitch wheel', ModWheel: 'mod wheel', Ribbon: 'touch strip',
  Crossfader: 'crossfader', ChordPad: 'chord pad', Arp: 'arpeggiator', NoteRibbon: 'note ribbon',
  Transport: 'transport', Matrix: 'mod matrix', Looper: 'looper', Macro: 'macro knob', Turing: 'Turing machine',
  Recorder: 'recorder', Orbit: 'orbit', Kinetic: 'kinetic pad', Constellation: 'constellation', Timbre: 'timbre pad',
  Router: 'router', Phrase: 'phrase', Setlist: 'setlist', Harmoniser: 'harmoniser', SplitZone: 'split zone',
  Constraint: 'constraint', Numpad: 'number pad',
});

export function performanceKindOf(control = null) {
  const children = control?._children;
  if (!children || children.Behavior) return '';
  return PERFORMANCE_KINDS[String(children.Core?.controlType ?? '')] ?? '';
}

export function roleWithNothingToOperate(control = null) {
  const children = control?._children;
  if (!children || children.Behavior) return undefined;
  const type = String(children.Core?.controlType ?? '');
  if (NOTHING_TO_OPERATE.has(type)) return '';
  if (HOLDS_CONTROLS.has(type)) return 'group';
  return undefined;
}
