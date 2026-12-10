/**
 * Which controls are scenery, and which of them can safely be folded into one ground layer.
 *
 * A big panel is mostly printed matter. The GAIA's 409 controls are 189 Labels and 27 Backgrounds —
 * legends, plate outlines, section headings — and 193 things that actually do something. Every one
 * of those 216 is currently a full CanvasControl: selection overlay, drag handlers, interaction
 * runtime, device-drop targets, nested-control reach. None of it is ever used, because a Label
 * cannot be bound, clicked, scripted or animated.
 *
 * WHY THIS IS INFERRED AND NOT DECLARED. Nothing in the panel format says "this is scenery", and
 * adding a flag would put the burden on whoever draws the panel — they would have to know the
 * optimisation exists, remember to set it, and be right. Worse, a wrong flag is a rendering bug
 * with no symptom at authoring time. So staticness is read off the component type instead, where it
 * is already a fact: COMPONENT_TYPES declares the sections each type has, and a type whose section
 * list contains no Mouse, no Value, no States, no Animations, no Scripts and no DeviceBindings is
 * structurally incapable of changing. Label declares Background, Text, Icon, Effects and
 * ContentLayout. There is no field on it that could move.
 *
 * The rule is one-directional on purpose: calling a dynamic control scenery breaks the panel, while
 * calling a scenery control dynamic only costs what it costs today. Every uncertain case therefore
 * resolves to "not scenery", including whole categories (any panel carrying scripts) that could
 * probably be folded with more analysis.
 */

import { COMPONENT_TYPES } from '../models/componentTypes.js';
import { getControlCore } from './controlOrder.js';
import { hasPatterns } from './patternLayers.js';
import { movesByItself } from './motionSources.js';
import { statesChangeSomething } from './quietStates.js';

/**
 * Sections whose presence means a control can change, be driven, or be touched.
 *
 * Listed rather than derived because the question each answers is a judgement, not a shape: `Icon`
 * and `ContentLayout` are as inert as `Text`, while `Value` and `HitZones` are not, and no property
 * of the section objects themselves distinguishes them. A section name absent from both this list
 * and a type's declared sections simply never comes up; a NEW section added to the model defaults
 * to inert, which is the wrong direction, so it is asserted against the real registry in
 * sceneryModel.test.js — a type that gains behaviour must gain it here too.
 */
// Not 'Animations' (2026-12-02): every control type an animation can go on now starts with the section,
// empty, so a Label or a Background carries it as it carries Text. An empty section is as inert as Text;
// one holding an animation that plays keeps its control out of the fold, per control (isScenery).
// Nor 'States' (2026-12-08), for the same reason: every type starts with quiet states that change
// nothing (utils/quietStates.js), and one whose states change how it looks is kept out per control.
const DYNAMIC_SECTIONS = new Set([
  'Assets',
  'Behavior',
  'Behaviors',
  'Bindings',
  'Children',
  'Designer',
  'DeviceBindings',
  'ExternalAPI',
  'Generators',
  'HitZones',
  'Links',
  'Mouse',
  'Parts',
  'PublishedProperties',
  'Scripts',
  'Value',
  'ValueChannels',
  'Variants',
]);

/**
 * Is a component TYPE incapable of doing anything?
 *
 * Core and Transform are on every control and neither is dynamic — a Transform can be edited, but
 * editing is what unfolds the control again, not something it does on its own.
 */
export function isSceneryType(controlType) {
  const type = COMPONENT_TYPES[controlType];
  if (!type) return false;                       // unknown type: assume it does something
  const sections = type.sections;
  if (!Array.isArray(sections)) return false;
  return !sections.some((name) => DYNAMIC_SECTIONS.has(name));
}

/** Whether a control's Animations section holds an animation that can play. */
export function animationsPlay(control) {
  const section = control?._children?.Animations;
  if (!section || section.enabled === false) return false;
  return Object.values(section._children ?? {}).some((node) => node && typeof node === 'object' && node.enabled !== false);
}

/** Every type in the registry that qualifies, for tests and for reporting. */
export function sceneryTypes() {
  return Object.keys(COMPONENT_TYPES).filter(isSceneryType).sort();
}

/**
 * Is this particular control scenery?
 *
 * The type decides almost all of it. What is left is the control having grown a section its type
 * never declared — which the document format allows, since expandControl fills in from the pristine
 * control of the type but does not strip what it finds.
 */
export function isScenery(control) {
  const core = getControlCore(control);
  if (!core) return false;
  if (!isSceneryType(core.controlType)) return false;
  for (const name of Object.keys(control?._children ?? {})) {
    if (DYNAMIC_SECTIONS.has(name)) return false;
  }
  // An animation of its own that plays (any kind, on any trigger): never folded. The section empty,
  // switched off, or holding only animations switched off, it is as still as Text.
  if (animationsPlay(control)) return false;
  // A state that changes how it looks (a hover colour, a pressed scale): never folded. Quiet states,
  // which every type starts with, change nothing and are as still as Text.
  if (statesChangeSomething(control?._children?.States)) return false;
  // A Label that shows something of a control (utils/labelShows.js) reads that control's value as
  // it moves: never folded into the still picture.
  if (String(control?._children?.Text?.shows ?? '')) return false;
  // A control moving by its own motion (utils/motionSources.js, `stillWhenOff`: a Label's underline or
  // marquee, a Shape's spin, an Image's drift) moves in Preview and the player: never folded either. Each
  // such section at its defaults is as inert as Text, which is why none is a dynamic section. 2026-12-01.
  if (movesByItself(control)) return false;
  // A pattern (utils/patternLayers.js) moves on its own, and the ground is a still picture; one that
  // does not move is rare enough to keep live rather than teach the ground to draw it. 2026-11-24.
  if (hasPatterns(control?._children?.Background)) return false;
  return true;
}

/*
 * WHY A SCRIPTED PANEL FOLDS.
 *
 * It used not to. Any panel carrying a script kept all of its controls live, on the reasoning that
 * a script can reach any control by id and set its text, colour or visibility, and nothing in the
 * script's shape says which ones it will touch. That cost the GAIA panel its entire fold — 193
 * Labels and 27 Backgrounds — for two scripts that between them name one control, a grid.
 *
 * The reasoning was wrong, and in an interesting way: it treated the ground as a snapshot. It is
 * not. The ground is baked from the control document and re-baked whenever that document changes,
 * so a script write that goes through the document simply appears. And for a control that can be
 * folded, a script write ALWAYS goes through the document — setValue's other two doors are the
 * player host and the live-value/channel path, and the live path requires a `Value` or
 * `ValueChannels` section, which is a dynamic section, which means the control was never scenery.
 * Nor can a script make a foldable control dynamic behind the ground's back: a control's sections
 * come from its type, and set() answers "not a section this control has". ce.panel.define used to
 * answer "has no States section" for a Label too; since 2026-12-08 every type but the TestBox starts
 * with quiet states, and a state a script defines is a document write like any other, so the plan,
 * read off the document, takes that control out of the ground. sceneryScripts.test.js pins all of it.
 *
 * What remains is a rate problem rather than a correctness one — an animation writing a folded
 * label sixty times a second would re-bake the ground sixty times a second — and that is handled
 * by dropping a control from the fold once a script has written to it. See
 * stores/scriptTouchedControls.js, including why that is observed at runtime rather than read out
 * of the script source, which cannot be done soundly.
 */

function boxOf(control) {
  const t = control?._children?.Transform ?? {};
  return {
    x: Number(t.x) || 0,
    y: Number(t.y) || 0,
    w: Number(t.width) || 0,
    h: Number(t.height) || 0,
  };
}

/**
 * A box as far as a scene's moves take it (sceneFormat.js sceneMoveReach): out by its travel each
 * way, grown by its largest scale about its centre, and, if it turns, to its diagonal.
 */
function reachedBox(box, reach) {
  if (!reach) return box;
  const scale = Math.max(1, Number(reach.scale) || 1);
  const across = reach.turns ? Math.hypot(box.w, box.h) * scale : 0;
  const growX = Math.max((box.w * (scale - 1)) / 2, (across - box.w) / 2, 0);
  const growY = Math.max((box.h * (scale - 1)) / 2, (across - box.h) / 2, 0);
  return {
    x: box.x - reach.left - growX,
    y: box.y - reach.up - growY,
    w: box.w + reach.left + reach.right + 2 * growX,
    h: box.h + reach.up + reach.down + 2 * growY,
  };
}

function overlaps(a, b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

/**
 * Split controls into the ground and what stays live, WITHOUT moving anything visually.
 *
 * The fold collapses scenery into a single layer behind every live control, and on a real panel the
 * two are thoroughly interleaved — the GAIA's scenery runs three controls deep before the first
 * live one, then alternates for the remaining four hundred. Folding all of it would drop 40 legends
 * behind the comboboxes and buttons they label, where an opaque background swallows them.
 *
 * So a scenery control folds only if nothing it covers is already beneath it: no live control
 * earlier in render order overlaps its box. Scenery that fails this stays live, costing what it
 * costs today and painting exactly where it did. Relative order within the ground is preserved, so
 * scenery-over-scenery is unaffected.
 *
 * The membership deliberately does NOT depend on what is selected or hovered. It was written that
 * way first, and it is a trap: the ground is cached against its own contents, so pulling one label
 * out to give it drag handles mints a new key and re-bakes the other 172 — several hundred
 * milliseconds, on every hover. The ground is a function of the panel alone. Holding a control live
 * is sceneryHoldSet's job, and it works by drawing over the ground rather than by changing it.
 */
export function planSceneryFold(orderedControls, neverFold = null, moves = null) {
  const controls = orderedControls ?? [];
  // A control a script has written to is treated exactly as a dynamic one: it stays live, and it
  // blocks anything it covers, so the overlap invariant below holds unchanged.
  const isGroundCandidate = controls.map((control) => {
    if (!isScenery(control)) return false;
    const id = getControlCore(control)?.id;
    return !(id != null && neverFold?.has(String(id)));
  });
  // A control a scene moves covers everywhere it goes, not only its box (sceneMoveReach).
  const boxes = controls.map((control) => reachedBox(boxOf(control), moves?.get?.(String(getControlCore(control)?.id ?? '')) ?? null));

  const ground = [];
  const live = [];
  const liveBoxes = [];

  // Blocking CASCADES, which is the part that is easy to get wrong: a label held back because it
  // covers a combobox is itself live now, so a second label printed over THAT one has to be held
  // back too. Deciding each control against the controls already placed — rather than against the
  // ones that merely looked foldable — is what makes the chain resolve. Walking in render order
  // means everything before `i` is already final.
  for (let i = 0; i < controls.length; i++) {
    const foldable = isGroundCandidate[i] && !liveBoxes.some((box) => overlaps(boxes[i], box));
    if (foldable) {
      ground.push(controls[i]);
      continue;
    }
    live.push(controls[i]);
    liveBoxes.push(boxes[i]);
  }

  return { ground, live };
}

/**
 * Which folded controls have to be drawn as real controls again, given the ones you asked for.
 *
 * The editor needs a folded control back the moment you point at it: selection is DOM-driven, so a
 * control nobody mounted cannot be clicked, and handles and drags need a real component. Since the
 * ground itself must not change (see planSceneryFold), the answer is to hide those controls inside
 * the baked ground and draw live copies over it.
 *
 * Drawing them over it moves them up the stack, so the seed is not enough on its own. A plate is
 * folded before the legends printed on it; hoisting the plate alone would put it in front of its own
 * legends and they would disappear. So the set closes over what it would cover: anything later in
 * the ground that overlaps something already in the set comes too, and the whole set is drawn in
 * render order, which preserves their order among themselves.
 *
 * Above the rest of the ground is where they belong, and BELOW every live control is also where they
 * belong — the fold already guarantees no live control drawn earlier overlaps a ground member, so a
 * hoisted control cannot be hidden by one, and the live controls drawn later are supposed to be on
 * top. Rendering the held set between the ground and the live controls satisfies both.
 */
export function sceneryHoldSet(ground, isSeed) {
  const controls = ground ?? [];
  if (!controls.length || typeof isSeed !== 'function') return { held: [], heldIds: new Set() };

  const boxes = controls.map(boxOf);
  const holding = controls.map((control) => !!isSeed(control));

  // One forward pass is enough: a control can only be pulled up by something before it, and by the
  // time it is reached every earlier member is already marked.
  for (let i = 0; i < controls.length; i++) {
    if (holding[i]) continue;
    for (let j = 0; j < i; j++) {
      if (holding[j] && overlaps(boxes[i], boxes[j])) { holding[i] = true; break; }
    }
  }

  const held = [];
  const heldIds = new Set();
  for (let i = 0; i < controls.length; i++) {
    if (!holding[i]) continue;
    held.push(controls[i]);
    const id = getControlCore(controls[i])?.id;
    if (id != null) heldIds.add(id);
  }
  return { held, heldIds };
}

// Exact content tokens avoid hash collisions. Immutable controls skip serialization;
// equal content (including undo) gets the same token while it remains cached.
const hashCache = new WeakMap();
const contentTokens = new Map();
let nextToken = 0;
function hashControl(control) {
  const cached = hashCache.get(control);
  if (cached !== undefined) return cached;
  const text = JSON.stringify(control);
  let token = contentTokens.get(text);
  if (token === undefined) {
    token = ++nextToken;
    contentTokens.set(text, token);
    if (contentTokens.size > 4096) contentTokens.delete(contentTokens.keys().next().value);
  }
  hashCache.set(control, token);
  return token;
}

/**
 * A key for the baked ground: same scenery, same string.
 *
 * Covers the controls' content and their order, so moving a label or retyping one re-bakes, and
 * editing a knob does not.
 */
export function sceneryFingerprint(ground) {
  if (!ground?.length) return 'empty';
  return `${ground.length}:${ground.map(hashControl).join('.')}`;
}
